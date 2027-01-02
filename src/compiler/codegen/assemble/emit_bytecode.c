/*
*  IRをx64の機械語にする
*  命令の選び方とレジスタの割り当ては`emit_asmcode.c`と同じ
*/

#include "../asmgen_common.h"
#include "../x64/encode.h"
#include "ir.h"
#include "asmgen.h"
#include "../../../assembler/as.h"

#define RAX 0
#define RCX 1
#define RDX 2
#define RSP 4
#define RBP 5
#define RSI 6
#define RDI 7

#define TRY(expr) do { if ((expr) == -1) return -1; } while (0)

// System V ABI の引数のレジスタ
static const int arg_regs[] = {RDI, RSI, RDX, RCX, 8, 9};

static int type_size(const enum InstructionType ty) {
    return resolve_ty_byte(convert_irtype_to_opsize(ty));
}

static struct X64Opnd local(const int32_t offset) {
    return x64_mem(RBP, offset);
}

static struct X64Opnd reg64(const int reg) {
    return x64_reg(reg, 8);
}

// `emit_asmcode.c`の`make_operand`に対応する
static int get_operand(const struct Instructions*restrict ir, const NodeIdx val,
    const enum InstructionType use_ty, struct X64Opnd*restrict out) {
    const int mem = find_stack_def(ir, val);
    if (mem != -1) {
        if (type_size(use_ty) > type_size(value_type(ir, val))) {
            LOG_ERR("型のサイズが合いません");
            return -1;
        }
        if (ir->types[mem] == IRT_STATIC) {
            if (ir->left_idx[mem] > INT32_MAX) {
                LOG_ERR("静的領域のオフセットが大きすぎます");
                return -1;
            }
            *out = x64_rip_mem((int32_t)ir->left_idx[mem]);
        } else {
            *out = local(stack_offset(ir, mem));
        }
        return 0;
    }

    NodeIdx def;
    switch (search_node_is_val(ir, val, &def)) {
        case OK_ConstNum: {
            const NodeIdx literal = ir->kinds[def] == IRK_Mov ? ir->left_idx[def] : ir->val_idx[def];
            *out = x64_imm(parse_literal(str_table_get(literal)));
            return 0;
        }
        case OK_Idx: {
            const int reg = find_reg_idx_by_val_idx(val);
            if (reg == -1) {
                LOG_ERR("stackはまだ未実装 idx -> %u", val);
                return -1;
            }
            *out = x64_reg(reg, type_size(ir->types[def]));
            return 0;
        }
    }
    LOG_ERR("条件がはみ出した");
    return -1;
}

static int alloc_reg(const NodeIdx val) {
    const int reg = bind_reg_to_val_idx(val);
    if (reg == -1) {
        LOG_ERR("レジスタが足りません(stackへの退避は未実装)");
    }
    return reg;
}

// `dst`のレジスタに`src`を入れて`op`を計算する
static int calc_into(struct AsmGen* self, const enum InstructionKind k, const int size,
    const struct X64Opnd src, const struct X64Opnd dst) {
    const enum X64Alu op = k == IRK_Add ? XA_Add : k == IRK_Sub ? XA_Sub : XA_Imul;
    // 32bitを超える即値は、別のレジスタに入れてから使う。32bitの計算では下位だけを使う
    if (src.kind == XO_Imm && (src.imm < INT32_MIN || src.imm > INT32_MAX)) {
        if (size != 8) {
            return x64_alu(self, op, size, x64_imm((int32_t)src.imm), dst);
        }
        const int tmp = dst.reg == RAX ? RCX : RAX;
        TRY(x64_push(self, reg64(tmp)));
        TRY(x64_mov(self, 8, src, reg64(tmp)));
        TRY(x64_alu(self, op, 8, reg64(tmp), dst));
        return x64_pop(self, tmp);
    }
    return x64_alu(self, op, size, src, dst);
}

// idiv, divはrdx:raxを割るので、使うレジスタをすべて退避する
static int calc_div(struct AsmGen* self, const int size, const int is_unsigned,
    const struct X64Opnd left, const struct X64Opnd right, const int dst, const int remainder) {
    TRY(x64_push(self, reg64(RAX)));
    TRY(x64_push(self, reg64(RCX)));
    TRY(x64_push(self, reg64(RDX)));
    // どちらの値がrax, rcx, rdxにあっても壊れないように、一旦積んでから降ろす
    TRY(x64_push(self, right.kind == XO_Reg ? reg64(right.reg) : right));
    TRY(x64_push(self, left.kind == XO_Reg ? reg64(left.reg) : left));
    TRY(x64_pop(self, RAX));
    TRY(x64_pop(self, RCX));
    if (is_unsigned) {
        // 符号なしは上位を0にする
        TRY(x64_alu(self, XA_Xor, 4, x64_reg(RDX, 4), x64_reg(RDX, 4)));
        TRY(x64_unary(self, XU_Div, size, x64_reg(RCX, size)));
    } else {
        TRY(x64_sign_extend_rax(self, size));
        TRY(x64_idiv(self, size, RCX));
    }
    if (remainder) {
        TRY(x64_mov(self, size, x64_reg(RDX, size), x64_reg(RAX, size)));
    }
    TRY(x64_pop(self, RDX));
    TRY(x64_pop(self, RCX));
    if (dst == RAX) {
        // 退避したraxは捨てる
        return x64_alu(self, XA_Add, 8, x64_imm(8), reg64(RSP));
    }
    TRY(x64_mov(self, size, x64_reg(RAX, size), x64_reg(dst, size)));
    return x64_pop(self, RAX);
}

int assemble_calcul_bytecode(struct AsmGen*restrict self, const struct Instructions*restrict ir, const NodeIdx idx) {
    const enum InstructionType ty = ir->types[idx];
    if (ty == IRT_I8) {
        LOG_ERR("charの計算はできません");
        return -1;
    }
    const int size = type_size(ty);
    struct X64Opnd left, right;
    TRY(get_operand(ir, ir->left_idx[idx], ty, &left));
    TRY(get_operand(ir, ir->right_idx[idx], ty, &right));
    // 左辺がここで最後なら、そのレジスタを結果に使い回せる
    release_dead_reg(ir, ir->left_idx[idx], idx);
    const int reg = alloc_reg(ir->val_idx[idx]);
    TRY(reg);
    const struct X64Opnd dst = x64_reg(reg, size);

    if (ir->kinds[idx] == IRK_Div || ir->kinds[idx] == IRK_Mod) {
        TRY(calc_div(self, size, is_unsigned_ty(ty), left, right, reg, ir->kinds[idx] == IRK_Mod));
    } else {
        if (!(left.kind == XO_Reg && left.reg == reg && left.size == size)) {
            TRY(x64_mov(self, size, left, dst));
        }
        TRY(calc_into(self, ir->kinds[idx], size, right, dst));
    }
    release_dead_reg(ir, ir->right_idx[idx], idx);
    release_dead_reg(ir, ir->val_idx[idx], idx);
    return 0;
}

static enum X64Cond cond_code(const enum InstructionKind k, const int is_unsigned) {
    if (is_unsigned) {
        switch (k) {
            case IRK_Lt: return XC_B;
            case IRK_Gt: return XC_A;
            case IRK_Le: return XC_BE;
            case IRK_Ge: return XC_AE;
            default: break;
        }
    }
    switch (k) {
        case IRK_Lt: return XC_L;
        case IRK_Gt: return XC_G;
        case IRK_Le: return XC_LE;
        case IRK_Ge: return XC_GE;
        case IRK_Ne: return XC_NE;
        default: return XC_E;
    }
}

// `dst`の値を`count`ビットずらす。`emit_asmcode.c`の`emit_shift`と同じ
static int calc_shift(struct AsmGen* self, const enum X64Shift op, const int size,
    const struct X64Opnd count, const int dst) {
    TRY(x64_push(self, reg64(RAX)));
    TRY(x64_push(self, reg64(RCX)));
    TRY(x64_push(self, count.kind == XO_Reg ? reg64(count.reg) : count));
    TRY(x64_push(self, reg64(dst)));
    TRY(x64_pop(self, RAX));
    TRY(x64_pop(self, RCX));
    TRY(x64_shift_cl(self, op, size, x64_reg(RAX, size)));
    TRY(x64_pop(self, RCX));
    if (dst == RAX) {
        return x64_alu(self, XA_Add, 8, x64_imm(8), reg64(RSP));
    }
    TRY(x64_mov(self, size, x64_reg(RAX, size), x64_reg(dst, size)));
    return x64_pop(self, RAX);
}

// シフトと比較
static int assemble_operator_bytecode(struct AsmGen*restrict self, const struct Instructions*restrict ir, const NodeIdx idx) {
    const enum InstructionKind k = ir->kinds[idx];
    const int is_shift = k == IRK_Shl || k == IRK_Shr;
    const NodeIdx lv = ir->left_idx[idx];
    const NodeIdx rv = ir->right_idx[idx];
    const enum InstructionType ty = is_shift ? ir->types[idx] : value_type(ir, lv);
    if (is_shift && ty == IRT_I8) {
        LOG_ERR("charの計算はできません");
        return -1;
    }
    const int size = type_size(ty);
    struct X64Opnd left, right;
    TRY(get_operand(ir, lv, ty, &left));
    TRY(get_operand(ir, rv, is_shift ? value_type(ir, rv) : ty, &right));
    release_dead_reg(ir, lv, idx);
    const int reg = alloc_reg(ir->val_idx[idx]);
    TRY(reg);
    const struct X64Opnd dst = x64_reg(reg, size);
    if (!(left.kind == XO_Reg && left.reg == reg && left.size == size)) {
        TRY(x64_mov(self, size, left, dst));
    }

    if (is_shift) {
        const enum X64Shift op = k == IRK_Shl ? XS_Shl
            : is_unsigned_ty(ty) ? XS_Shr : XS_Sar;
        if (right.kind == XO_Imm) {
            TRY(x64_shift_imm(self, op, size, (int)(right.imm & (size == 8 ? 63 : 31)), dst));
        } else {
            TRY(calc_shift(self, op, size, right, reg));
        }
    } else {
        if (right.kind == XO_Imm && size != 8) {
            right.imm = (int32_t)right.imm;
        }
        if (right.kind == XO_Imm && (right.imm < INT32_MIN || right.imm > INT32_MAX)) {
            const int tmp = reg == RAX ? RCX : RAX;
            TRY(x64_push(self, reg64(tmp)));
            TRY(x64_mov(self, 8, right, reg64(tmp)));
            TRY(x64_alu(self, XA_Cmp, 8, reg64(tmp), dst));
            TRY(x64_pop(self, tmp));
        } else {
            TRY(x64_alu(self, XA_Cmp, size, right, dst));
        }
        TRY(x64_setcc(self, cond_code(k, is_unsigned_ty(ty)), reg));
        TRY(x64_movzx8(self, reg, reg));
    }
    release_dead_reg(ir, rv, idx);
    release_dead_reg(ir, ir->val_idx[idx], idx);
    return 0;
}

// `ty`の値を符号に合わせて64bitに拡張して、`dst`のレジスタに入れる
static int extend_into(struct AsmGen* self, const enum InstructionType ty,
    const struct X64Opnd src, const int dst) {
    switch (ty) {
        case IRT_I8: return x64_movsx64(self, 1, src, dst);
        case IRT_I16: return x64_movsx64(self, 2, src, dst);
        case IRT_U16: return x64_movzx16(self, src, dst);
        case IRT_I32: return x64_movsx64(self, 4, src, dst);
        // 32bitの`mov`は上位を0にする
        case IRT_U32: return x64_mov(self, 4, src, x64_reg(dst, 4));
        default: return x64_mov(self, 8, src, reg64(dst));
    }
}

// IRK_Ret
static int assemble_ret(struct AsmGen*restrict self, const struct Instructions*restrict ir, const NodeIdx idx) {
    const NodeIdx val = ir->left_idx[idx];
    const enum InstructionType ty = ir->types[idx];
    const enum InstructionType val_ty = value_type(ir, val);
    struct X64Opnd src;

    // 戻り値より狭い値や16bit以下の値(定数以外)は、符号に合わせて拡張して返す
    if (type_size(val_ty) < type_size(ty) || type_size(val_ty) < 4) {
        TRY(get_operand(ir, val, val_ty, &src));
        if (src.kind != XO_Imm) {
            TRY(extend_into(self, val_ty, src, RAX));
            TRY(x64_leave(self));
            return x64_ret(self);
        }
    }

    TRY(get_operand(ir, val, ty, &src));
    // 16bit以下の定数は32bitで返す
    const int size = type_size(ty) < 4 ? 4 : type_size(ty);
    if (src.kind == XO_Imm || find_reg_idx_by_val_idx(val) != RAX) {
        TRY(x64_mov(self, size, src, x64_reg(RAX, size)));
    }
    TRY(x64_leave(self));
    return x64_ret(self);
}

// IRK_Mem: 元の値(right_idx)をスタックに書き込む
static int assemble_stack_var(struct AsmGen*restrict self, const struct Instructions*restrict ir, const NodeIdx idx) {
    const int is_static = ir->types[idx] == IRT_STATIC;
    if (!is_static && ir->types[idx] != IRT_STACK) {
        LOG_ERR("未対応のメモリ領域です: %d", ir->types[idx]);
        return -1;
    }
    const NodeIdx val = ir->right_idx[idx];
    const enum InstructionType ty = value_type(ir, val);
    const int size = type_size(ty);
    if (is_static && ir->left_idx[idx] > INT32_MAX) {
        LOG_ERR("静的領域のオフセットが大きすぎます");
        return -1;
    }
    const struct X64Opnd dst = is_static
        ? x64_rip_mem((int32_t)ir->left_idx[idx])
        : local(stack_offset(ir, idx));
    struct X64Opnd src;
    TRY(get_operand(ir, val, ty, &src));

    if (src.kind == XO_Mem) {
        // メモリ同士の mov はできないので、レジスタを一時的に使う
        const int tmp = alloc_reg(ir->val_idx[idx]);
        TRY(tmp);
        TRY(x64_mov(self, size, src, x64_reg(tmp, size)));
        TRY(x64_mov(self, size, x64_reg(tmp, size), dst));
        release_reg_by_val_idx(ir->val_idx[idx]);
    } else if (src.kind == XO_Imm && size == 8 && (src.imm < INT32_MIN || src.imm > INT32_MAX)) {
        TRY(x64_push(self, reg64(RAX)));
        TRY(x64_mov(self, 8, src, reg64(RAX)));
        TRY(x64_mov(self, 8, reg64(RAX), dst));
        TRY(x64_pop(self, RAX));
    } else {
        TRY(x64_mov(self, size, src, dst));
    }
    release_dead_reg(ir, val, idx);
    return 0;
}

static int assemble_load(struct AsmGen*restrict self, const struct Instructions*restrict ir, const NodeIdx idx) {
    const int reg = alloc_reg(ir->val_idx[idx]);
    TRY(reg);
    const int size = type_size(ir->types[idx]);
    const uint32_t base = ir->left_idx[idx];
    const int offset = (int)ir->right_idx[idx];
    const int static_mem = find_static_def(ir, base);

    if (base & IR_INDIRECT) {
        TRY(x64_mov(self, 8, local(-(int)(base & ~IR_INDIRECT)), reg64(reg)));
        TRY(x64_mov(self, size, x64_mem(reg, offset), x64_reg(reg, size)));
    } else if (static_mem != -1) {
        const uint64_t target = (uint64_t)ir->left_idx[static_mem] + ir->right_idx[idx];
        if (target > INT32_MAX) {
            LOG_ERR("静的領域のオフセットが大きすぎます");
            return -1;
        }
        TRY(x64_mov(self, size, x64_rip_mem((int32_t)target), x64_reg(reg, size)));
    } else {
        TRY(x64_mov(self, size, local(offset - (int)base), x64_reg(reg, size)));
    }
    release_dead_reg(ir, ir->val_idx[idx], idx);
    return 0;
}

// `value_ty`の値を64bitにしてrcxに入れる
static int load_rcx(struct AsmGen* self, const enum InstructionType value_ty, const struct X64Opnd src) {
    if (src.kind == XO_Imm) {
        return x64_mov(self, 8, src, reg64(RCX));
    }
    return extend_into(self, value_ty, src, RCX);
}

static int assemble_store(struct AsmGen*restrict self, const struct Instructions*restrict ir, const NodeIdx idx) {
    const NodeIdx val = ir->right_idx[idx];
    const enum InstructionType val_ty = value_type(ir, val);
    struct X64Opnd src;
    TRY(get_operand(ir, val, val_ty, &src));
    const int size = type_size(ir->types[idx]);
    const uint32_t base = ir->val_idx[idx];
    const int offset = (int)ir->left_idx[idx];
    const int static_mem = find_static_def(ir, base);

    // 32bitの即値はそのまま書き込む。それ以外はraxを壊す前にrcxへ符号拡張で移す
    const int imm = src.kind == XO_Imm && src.imm >= INT32_MIN && src.imm <= INT32_MAX;
    struct X64Opnd operand = src;
    if (!imm) {
        TRY(x64_push(self, reg64(RCX)));
        TRY(load_rcx(self, val_ty, src));
        operand = x64_reg(RCX, size);
    }

    if (base & IR_INDIRECT) {
        TRY(x64_push(self, reg64(RAX)));
        TRY(x64_mov(self, 8, local(-(int)(base & ~IR_INDIRECT)), reg64(RAX)));
        TRY(x64_mov(self, size, operand, x64_mem(RAX, offset)));
        TRY(x64_pop(self, RAX));
    } else if (static_mem != -1) {
        const uint64_t target = (uint64_t)ir->left_idx[static_mem] + ir->left_idx[idx];
        if (target > INT32_MAX) {
            LOG_ERR("静的領域のオフセットが大きすぎます");
            return -1;
        }
        TRY(x64_mov(self, size, operand, x64_rip_mem((int32_t)target)));
    } else {
        TRY(x64_mov(self, size, operand, local(offset - (int)base)));
    }
    if (!imm) {
        TRY(x64_pop(self, RCX));
    }
    release_dead_reg(ir, val, idx);
    return 0;
}

static int assemble_addr(struct AsmGen*restrict self, const struct Instructions*restrict ir, const NodeIdx idx) {
    const int reg = alloc_reg(ir->val_idx[idx]);
    TRY(reg);
    TRY(x64_lea(self, local(-(int)ir->left_idx[idx]), reg));
    release_dead_reg(ir, ir->val_idx[idx], idx);
    return 0;
}

static int pointer_reg(const NodeIdx ptr) {
    const int reg = find_reg_idx_by_val_idx(ptr);
    if (reg == -1) {
        LOG_ERR("ポインタがレジスタにありません: %u", ptr);
    }
    return reg;
}

static int assemble_load_ptr(struct AsmGen*restrict self, const struct Instructions*restrict ir, const NodeIdx idx) {
    const NodeIdx ptr = ir->left_idx[idx];
    const int src = pointer_reg(ptr);
    TRY(src);
    release_dead_reg(ir, ptr, idx);
    const int reg = alloc_reg(ir->val_idx[idx]);
    TRY(reg);
    const int size = type_size(ir->types[idx]);
    TRY(x64_mov(self, size, x64_mem(src, 0), x64_reg(reg, size)));
    release_dead_reg(ir, ir->val_idx[idx], idx);
    return 0;
}

static int assemble_store_ptr(struct AsmGen*restrict self, const struct Instructions*restrict ir, const NodeIdx idx) {
    const NodeIdx ptr = ir->val_idx[idx];
    const NodeIdx val = ir->right_idx[idx];
    const int ptr_reg = pointer_reg(ptr);
    TRY(ptr_reg);
    const enum InstructionType val_ty = value_type(ir, val);
    const int size = type_size(ir->types[idx]);
    struct X64Opnd src;
    TRY(get_operand(ir, val, val_ty, &src));

    TRY(x64_push(self, reg64(RAX)));
    TRY(x64_push(self, reg64(RCX)));
    TRY(x64_push(self, reg64(ptr_reg)));
    TRY(load_rcx(self, val_ty, src));
    TRY(x64_pop(self, RAX));
    TRY(x64_mov(self, size, x64_reg(RCX, size), x64_mem(RAX, 0)));
    TRY(x64_pop(self, RCX));
    TRY(x64_pop(self, RAX));

    release_dead_reg(ir, val, idx);
    if (val != ptr) {
        release_dead_reg(ir, ptr, idx);
    }
    return 0;
}

// 後で埋める場所を追加する
static int push_fixup(struct AsmGen* self, const struct Fixup fixup) {
    if (self->fixup_len >= self->fixup_cap) {
        const uint32_t new_cap = self->fixup_cap + INIT_MALLOC_MEM_LEN;
        struct Fixup* tmp = realloc(self->fixups, sizeof(*tmp) * (size_t)new_cap);
        if (tmp == NULL) {
            LOG_ERR("メモリの確保に失敗しました");
            return -1;
        }
        self->fixups = tmp;
        self->fixup_cap = new_cap;
    }
    self->fixups[self->fixup_len++] = fixup;
    return 0;
}

static int assemble_call(struct AsmGen*restrict self, const struct Instructions*restrict ir, const NodeIdx idx) {
    // 呼び出し先で壊れるので、使用中のレジスタをすべて退避する
    int saved[64];
    int saved_len = 0;
    for (int r = 0; r < reg_alloc.reg_room_len; r++) {
        if (reg_alloc.reg_room[r] == RS_InUsed && reg_alloc.reg_idx_bind[r] != -1) {
            saved[saved_len++] = r;
            TRY(x64_push(self, reg64(r)));
        }
    }
    // callの時点でrspを16バイト境界にする
    const int pad = saved_len % 2;
    if (pad) {
        TRY(x64_alu(self, XA_Sub, 8, x64_imm(8), reg64(RSP)));
    }

    // 引数を一旦積んでから引数のレジスタに降ろす
    const NodeIdx argc = ir->right_idx[idx];
    const NodeIdx first = idx - argc;
    for (NodeIdx i = first; i < idx; i++) {
        const uint32_t v = ir->left_idx[i];
        if (ir->kinds[i] == IRK_ArgAddr) {
            if (v & IR_INDIRECT) {
                TRY(x64_push(self, local(-(int)(v & ~IR_INDIRECT))));
            } else {
                TRY(x64_push(self, reg64(RBP)));
                TRY(x64_sub_at_rsp(self, (int32_t)v));
            }
            continue;
        }
        const int reg = find_reg_idx_by_val_idx(v);
        if (find_stack_def(ir, v) == -1 && reg != -1) {
            TRY(x64_push(self, reg64(reg)));
        } else {
            struct X64Opnd src;
            TRY(get_operand(ir, v, value_type(ir, v), &src));
            TRY(x64_push(self, src));
        }
    }
    for (NodeIdx i = argc; i-- > 0;) {
        TRY(x64_pop(self, arg_regs[i]));
    }
    // 飛び先は全部の関数を生成した後で埋める
    struct Fixup fixup = {.kind = FX_Call, .name = ir->left_idx[idx]};
    TRY(x64_call(self, &fixup.pos));
    TRY(push_fixup(self, fixup));

    // 退避したレジスタと重ならないように、引数を解放する前に確保する
    const NodeIdx val = ir->val_idx[idx];
    if (val != UINT32_MAX) {
        const int dst = alloc_reg(val);
        TRY(dst);
        TRY(x64_mov(self, 8, reg64(RAX), reg64(dst)));
    }
    if (pad) {
        TRY(x64_alu(self, XA_Add, 8, x64_imm(8), reg64(RSP)));
    }
    for (int i = saved_len; i-- > 0;) {
        TRY(x64_pop(self, saved[i]));
    }
    for (NodeIdx i = first; i < idx; i++) {
        if (ir->kinds[i] == IRK_Arg) {
            release_dead_reg(ir, ir->left_idx[i], idx);
        }
    }
    if (val != UINT32_MAX) {
        release_dead_reg(ir, val, idx);
    }
    return 0;
}

// フラグを立てる命令。`emit_asmcode.c`の`assemble_flags_asmcode`と同じ
static int assemble_flags(struct AsmGen*restrict self, const struct Instructions*restrict ir, const NodeIdx idx) {
    const NodeIdx lv = ir->left_idx[idx];
    const NodeIdx rv = ir->right_idx[idx];
    const enum InstructionType ty = ir->types[idx];
    const int size = type_size(ty);
    struct X64Opnd left, right;
    TRY(get_operand(ir, lv, ty, &left));
    TRY(get_operand(ir, rv, ty, &right));
    release_dead_reg(ir, lv, idx);
    const int reg = alloc_reg(ir->val_idx[idx]);
    TRY(reg);
    const struct X64Opnd dst = x64_reg(reg, size);
    if (!(left.kind == XO_Reg && left.reg == reg && left.size == size)) {
        TRY(x64_mov(self, size, left, dst));
    }
    const enum X64Alu op = ir->kinds[idx] == IRK_AddFlags ? XA_Add
        : ir->kinds[idx] == IRK_MulFlags ? XA_Imul : XA_Cmp;
    if (right.kind == XO_Imm && size != 8) {
        right.imm = (int32_t)right.imm;
    }
    if (right.kind == XO_Imm && (right.imm < INT32_MIN || right.imm > INT32_MAX)) {
        const int tmp = reg == RAX ? RCX : RAX;
        TRY(x64_push(self, reg64(tmp)));
        TRY(x64_mov(self, 8, right, reg64(tmp)));
        TRY(x64_alu(self, op, 8, reg64(tmp), dst));
        TRY(x64_pop(self, tmp));
    } else {
        TRY(x64_alu(self, op, size, right, dst));
    }
    release_dead_reg(ir, rv, idx);
    release_dead_reg(ir, ir->val_idx[idx], idx);
    return 0;
}

// IRK_Jmp, IRK_JmpIf, IRK_Jcc。IRK_JmpIfは値が0のときだけ飛ぶ
static int assemble_jmp(struct AsmGen*restrict self, const struct Instructions*restrict ir, const NodeIdx idx) {
    struct Fixup fixup = {.kind = FX_Jmp, .scope = ir->right_idx[idx], .id = ir->left_idx[idx]};
    if (ir->kinds[idx] == IRK_Jmp) {
        TRY(x64_jmp(self, &fixup.pos));
        return push_fixup(self, fixup);
    }
    if (ir->kinds[idx] == IRK_Jcc) {
        TRY(x64_jcc(self, (enum X64Cond)ir->val_idx[idx], &fixup.pos));
        return push_fixup(self, fixup);
    }

    const NodeIdx val = ir->val_idx[idx];
    const enum InstructionType ty = value_type(ir, val);
    struct X64Opnd src;
    TRY(get_operand(ir, val, ty, &src));
    // 定数同士はcmpできないので、ここで判定する
    if (src.kind == XO_Imm) {
        if (src.imm != 0) {
            return 0;
        }
        TRY(x64_jmp(self, &fixup.pos));
        return push_fixup(self, fixup);
    }
    TRY(x64_alu(self, XA_Cmp, type_size(ty), x64_imm(0), src));
    TRY(x64_je(self, &fixup.pos));
    TRY(push_fixup(self, fixup));
    release_dead_reg(ir, val, idx);
    return 0;
}

// ELFのエントリポイント。`main`を呼んで、戻り値で`exit`する
int assemble_start_bytecode(struct AsmGen* self) {
    const int name = push_str_table("_start", 6);
    TRY(name);
    struct Fixup fixup = {.kind = FX_Call, .name = (NodeIdx)name};
    TRY(x64_call(self, &fixup.pos));
    TRY(push_fixup(self, fixup));
    TRY(x64_mov(self, 4, x64_reg(RAX, 4), x64_reg(RDI, 4)));
    // 60はLinuxのexit
    TRY(x64_mov(self, 4, x64_imm(60), x64_reg(RAX, 4)));
    return x64_syscall(self);
}

// 関数の先頭とジャンプ先の位置を記録する。関数の先頭ではフレームを作る
int assemble_label_bytecode(
    struct AsmGen*restrict self, 
    const struct Instructions*restrict ir, 
    const NodeIdx idx
) {
    if (ir->types[idx] != IRT_FUNC) {
        return push_fixup(self, (struct Fixup){
            .kind = FX_Label,
            .pos = (uint32_t)self->asm_code_len,
            .scope = ir->right_idx[idx],
            .id = ir->left_idx[idx],
        });
    }
    if (add_func_idx_info(self, idx) != 0) {
        return -1;
    }
    TRY(x64_push(self, reg64(RBP)));
    TRY(x64_mov(self, 8, reg64(RSP), reg64(RBP)));
    return x64_alu(self, XA_Sub, 8, x64_imm((int64_t)ir->right_idx[idx]), reg64(RSP));
}

static int encode_asm_line(struct AsmGen* self, const char* line) {
    if (as_encode_line(self, line) == -1) {
        LOG_ERR("inline asm を変換できません");
        return -1;
    }
    return 0;
}

// `emit_asmcode`側の`assemble_inline_asm_code`と同じ内容を機械語にする
static int assemble_inline_asm(struct AsmGen*restrict self, const struct Instructions*restrict ir, const NodeIdx idx) {
    char line[64];
    if (ir->kinds[idx] == IRK_AsmOperand) {
        const int r = asm_operand_move(ir, idx, 0, line, sizeof(line));
        return r != 0 ? (r > 0 ? 0 : -1) : encode_asm_line(self, line);
    }
    if (ir->kinds[idx] == IRK_Asm) {
        char* expanded = asm_expand_line(ir, idx);
        if (expanded == NULL) {
            return -1;
        }
        const int r = encode_asm_line(self, expanded);
        free(expanded);
        return r;
    }
    int saved[64];
    int saved_len = 0;
    for (int r = 0; r < reg_alloc.reg_room_len; r++) {
        if (reg_alloc.reg_room[r] == RS_InUsed && reg_alloc.reg_idx_bind[r] != -1) {
            saved[saved_len++] = r;
        }
    }
    if (ir->kinds[idx] == IRK_AsmBegin) {
        for (int i = 0; i < saved_len; i++) {
            TRY(x64_push(self, reg64(saved[i])));
        }
        if (saved_len % 2) {
            TRY(x64_alu(self, XA_Sub, 8, x64_imm(8), reg64(RSP)));
        }
        return 0;
    }
    uint32_t begin = idx;
    while (ir->kinds[begin] != IRK_AsmBegin) {
        begin--;
    }
    for (uint32_t op = begin + 1; ir->kinds[op] == IRK_AsmOperand; op++) {
        const int r = asm_operand_move(ir, op, 1, line, sizeof(line));
        TRY(r);
        if (r == 0) {
            TRY(encode_asm_line(self, line));
        }
    }
    if (saved_len % 2) {
        TRY(x64_alu(self, XA_Add, 8, x64_imm(8), reg64(RSP)));
    }
    for (int i = saved_len; i-- > 0;) {
        TRY(x64_pop(self, saved[i]));
    }
    return 0;
}

int assemble_bytecode(struct AsmGen*restrict self, const struct Instructions*restrict ir, const NodeIdx idx) {
    switch (ir->kinds[idx]) {
        case IRK_Add:
        case IRK_Sub:
        case IRK_Mul:
        case IRK_Div:
        case IRK_Mod:
            return assemble_calcul_bytecode(self, ir, idx);
        case IRK_Shl:
        case IRK_Shr:
        case IRK_Eq:
        case IRK_Lt:
        case IRK_Gt:
        case IRK_Le:
        case IRK_Ge:
        case IRK_Ne:
            return assemble_operator_bytecode(self, ir, idx);
        case IRK_CmpFlags:
        case IRK_AddFlags:
        case IRK_MulFlags:
            return assemble_flags(self, ir, idx);
        case IRK_Jcc:
        case IRK_Jmp:
        case IRK_JmpIf:
            return assemble_jmp(self, ir, idx);
        case IRK_Ret:
            return assemble_ret(self, ir, idx);
        case IRK_AsmBegin:
        case IRK_AsmOperand:
        case IRK_AsmEnd:
        case IRK_Asm:
            return assemble_inline_asm(self, ir, idx);
        case IRK_Mem:
            return assemble_stack_var(self, ir, idx);
        case IRK_Load:
            return assemble_load(self, ir, idx);
        case IRK_Store:
            return assemble_store(self, ir, idx);
        case IRK_Addr:
            return assemble_addr(self, ir, idx);
        case IRK_LoadPtr:
            return assemble_load_ptr(self, ir, idx);
        case IRK_StorePtr:
            return assemble_store_ptr(self, ir, idx);
        case IRK_Param:
            return x64_mov(self, 8, reg64(arg_regs[ir->right_idx[idx]]), local(-(int)ir->left_idx[idx]));
        case IRK_Call:
            return assemble_call(self, ir, idx);
        case IRK_END_FUNC:
            TRY(x64_leave(self));
            return x64_ret(self);
        case IRK_Mov:
        case IRK_Arg:
        case IRK_ArgAddr:
            // 定数は使う側で埋め込み、引数は IRK_Call でまとめて出力する
            return 0;
        default:
            LOG_ERR("機械語にできない命令です: %d", ir->kinds[idx]);
            return -1;
    }
}

// 名前が`name`の関数の位置。なければ -1
static int64_t find_func_off(const struct AsmGen*restrict self, const struct Instructions*restrict ir, const NodeIdx name) {
    for (uint32_t i = 0; i < self->func_label_len; i++) {
        const NodeIdx label = self->func_label_idx[i].idx;
        if (strcmp(str_table_get(ir->left_idx[label]), str_table_get(name)) == 0) {
            return self->func_label_idx[i].off;
        }
    }
    return -1;
}

// `call`と`jmp`の飛び先を埋める
int link_bytecode(struct AsmGen*restrict self, const struct Instructions*restrict ir) {
    for (uint32_t i = 0; i < self->fixup_len; i++) {
        const struct Fixup* f = &self->fixups[i];
        if (f->kind == FX_Label) {
            continue;
        }
        int64_t target = -1;
        if (f->kind == FX_Call) {
            target = find_func_off(self, ir, f->name);
            if (target < 0) {
                LOG_ERR("呼び出す関数がありません: %s", str_table_get(f->name));
                return -1;
            }
        } else {
            for (uint32_t l = 0; l < self->fixup_len; l++) {
                const struct Fixup* label = &self->fixups[l];
                if (label->kind == FX_Label && label->scope == f->scope && label->id == f->id) {
                    target = label->pos;
                    break;
                }
            }
            if (target < 0) {
                LOG_ERR("飛び先のラベルがありません");
                return -1;
            }
        }
        x64_patch_rel32(self, f->pos, (uint32_t)target);
    }
    return 0;
}
