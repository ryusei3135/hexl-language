#include <stdarg.h>
#include <stdint.h>

#include "../asmgen_common.h"
#include "ir.h"
#include "asmgen.h"


static const char* one_operand_fmt = "%s %s\n";

// `mem_idx` の IRK_Mem 命令が確保した場所の、rbpからのオフセット
int stack_offset(const struct Instructions* ir, const NodeIdx mem_idx) {
    int func = -1;
    int offset = 0;
    for (NodeIdx i = 0; i <= mem_idx; i++) {
        if (ir->kinds[i] == IRK_Label && ir->types[i] == IRT_FUNC) {
            func++;
            // 構造体などの領域の下にスカラー変数を置く
            offset = -(int)ir->val_idx[i];
        } else if (ir->kinds[i] == IRK_Mem && ir->types[i] == IRT_STACK) {
            offset -= resolve_ty_byte(ir->stack_frame[func][ir->left_idx[i]]);
        }
    }
    return offset;
}

// 値 `val` がスタック上の変数なら、その IRK_Mem 命令の位置を返す。違えば -1
int find_stack_def(const struct Instructions* ir, const NodeIdx val) {
    for (NodeIdx i = 0; i < ir->ir_len; i++) {
        if (ir->kinds[i] == IRK_Mem && ir->val_idx[i] == val &&
            (ir->types[i] == IRT_STACK || ir->types[i] == IRT_STATIC)) {
            return (int)i;
        }
    }
    return -1;
}

int find_static_def(const struct Instructions* ir, const NodeIdx val) {
    for (NodeIdx i = 0; i < ir->ir_len; i++) {
        if (ir->kinds[i] == IRK_Mem && ir->types[i] == IRT_STATIC &&
            ir->val_idx[i] == val) {
            return (int)i;
        }
    }
    return -1;
}

// 値の型を、それを定義した命令から取得する。スタック変数は元の値の型
enum InstructionType value_type(const struct Instructions* ir, const NodeIdx val) {
    const int mem = find_stack_def(ir, val);
    if (mem != -1) {
        return value_type(ir, ir->right_idx[mem]);
    }
    NodeIdx def_idx;
    search_node_is_val(ir, val, &def_idx);
    return ir->types[def_idx];
}

// 値を64bitに拡張して読む命令。`uint`は32bitのレジスタに書くと上位が0になる
static const char* extend_mnemo(const enum InstructionType ty) {
    switch (ty) {
        case IRT_I8: return "movsbq";
        case IRT_I16: return "movswq";
        case IRT_U16: return "movzwq";
        case IRT_I32: return "movslq";
        case IRT_U32: return "movl";
        default: return "movq";
    }
}

static int is_imm32(const char* src);

// `use_ty` は値を使う命令の型。エラーはNULLを返す
static char* make_operand(
    const struct Instructions* ir,
    const NodeIdx idx,
    const enum InstructionType use_ty
) {
    NodeIdx instruction_idx;
    save_buf_len();

    const int mem = find_stack_def(ir, idx);
    if (mem != -1) {
        // スタックより大きいサイズで読むと隣の変数まで読んでしまう
        if (resolve_ty_byte(resolve_ty_opsize(use_ty)) >
            resolve_ty_byte(resolve_ty_opsize(value_type(ir, idx)))) {
            LOG_ERR("型のサイズが合いません");
            return NULL;
        }
        if (ir->types[mem] == IRT_STATIC) {
            append_buf_format(".Lhexl_static+%u(%%rip)", ir->left_idx[mem]);
        } else {
            append_buf_format("%d(%%rbp)", stack_offset(ir, mem));
        }
        return copy_buf_since_saved_len();
    }
    
    switch (search_node_is_val(ir, idx, &instruction_idx)) {
        case OK_ConstNum:
            fmt_numliteral_val(ir->kinds[instruction_idx] == IRK_Mov
                ? ir->left_idx[instruction_idx]
                : ir->val_idx[instruction_idx]);
            return copy_buf_since_saved_len();
        case OK_Idx: {
            int reg = find_reg_idx_by_val_idx(idx);
            if (reg == -1) {
                LOG_ERR("stackはまだ未実装 idx -> %d", idx);
                return NULL;
            }
            append_buf_format("%s", get_x64_register_txt(
                reg, convert_irtype_to_opsize(ir->types[instruction_idx])));
            return copy_buf_since_saved_len();
        }
    }

    LOG_ERR("条件がはみ出した");
    return NULL;
}

// `jmp`の飛び先のラベルの位置。なければ ir_len
static NodeIdx jmp_target(const struct Instructions* ir, const NodeIdx jmp) {
    NodeIdx i = 0;
    while (i < ir->ir_len && !(ir->kinds[i] == IRK_Label && ir->types[i] != IRT_FUNC &&
            ir->left_idx[i] == ir->left_idx[jmp] && ir->right_idx[i] == ir->right_idx[jmp])) {
        i++;
    }
    return i;
}

static int is_used_in(const struct Instructions* ir, const NodeIdx val,
    const NodeIdx from, const NodeIdx to);

// 値 `val` を定義する命令の位置
static NodeIdx def_position(
    const struct Instructions* ir,
    const NodeIdx val
) {
    for (NodeIdx i = 0; i < ir->ir_len; i++) {
        switch (ir->kinds[i]) {
            case IRK_Add: case IRK_Sub: case IRK_Mul: case IRK_Div:
            case IRK_Shl: case IRK_Shr: case IRK_Eq: case IRK_Lt: case IRK_Gt: case IRK_Le: case IRK_Ge:
            case IRK_Ne: case IRK_Mod:
            case IRK_Load: case IRK_Call: case IRK_Mem: case IRK_Mov:
            case IRK_Addr: case IRK_LoadPtr:
                if (ir->val_idx[i] == val) return i;
                break;
            default:
                break;
        }
    }
    return ir->ir_len;
}

// `val` が `idx` より後の命令で使われるか
static int is_used_after(const struct Instructions* ir, const NodeIdx val, const NodeIdx idx) {
    if (is_used_in(ir, val, idx + 1, ir->ir_len)) {
        return 1;
    }
    // ループの前で定義した値をループの中で使うなら、後ろに戻る`jmp`まで残す
    for (NodeIdx j = idx + 1; j < ir->ir_len; j++) {
        if (ir->kinds[j] != IRK_Jmp && ir->kinds[j] != IRK_JmpIf && ir->kinds[j] != IRK_Jcc) {
            continue;
        }
        const NodeIdx target = jmp_target(ir, j);
        if (target < j && def_position(ir, val) < target && is_used_in(ir, val, target, j + 1)) {
            return 1;
        }
    }
    return 0;
}

// `from`以上`to`未満の命令で`val`が使われるか
static int is_used_in(const struct Instructions* ir, const NodeIdx val,
    const NodeIdx from, const NodeIdx to) {
    for (NodeIdx i = from; i < to; i++) {
        switch (ir->kinds[i]) {
            case IRK_Add:
            case IRK_Sub:
            case IRK_Mul:
            case IRK_Div:
            case IRK_Shl: case IRK_Shr: case IRK_Eq: case IRK_Lt: case IRK_Gt: case IRK_Le: case IRK_Ge:
            case IRK_Ne: case IRK_Mod:
                if (ir->left_idx[i] == val || ir->right_idx[i] == val) return 1;
                break;
            case IRK_Ret:
                if (ir->left_idx[i] == val) return 1;
                break;
            case IRK_Mem:
            case IRK_Store:
                if (ir->right_idx[i] == val) return 1;
                break;
            case IRK_Arg:
            case IRK_LoadPtr:
                if (ir->left_idx[i] == val) return 1;
                break;
            case IRK_StorePtr:
                if (ir->val_idx[i] == val || ir->right_idx[i] == val) return 1;
                break;
            case IRK_JmpIf:
                if (ir->val_idx[i] == val) return 1;
                break;
            case IRK_CmpFlags: case IRK_AddFlags: case IRK_MulFlags:
                if (ir->left_idx[i] == val || ir->right_idx[i] == val) return 1;
                break;
            default:
                break;
        }
    }
    return 0;
}

// これ以上使わない値のレジスタを解放する(定数はレジスタを持たない)
void release_dead_reg(const struct Instructions* ir, const NodeIdx val, const NodeIdx idx) {
    if (find_reg_idx_by_val_idx(val) != -1 && !is_used_after(ir, val, idx)) {
        release_reg_by_val_idx(val);
    }
}

// `enum JmpCc`の順の条件ジャンプ
static const char* const jcc_names[] = {
    "jo", "jno", "jb", "jae", "je", "jne", "jbe", "ja",
    "js", "jns", "jp", "jnp", "jl", "jge", "jle", "jg",
};

// `jmp`のアセンブリコードを出力。IRK_JmpIfは値が0のときだけ飛ぶ
int assemble_jmp_code(const struct Instructions* ir, const NodeIdx idx) {
    const NodeIdx scope = ir->right_idx[idx];
    const NodeIdx id = ir->left_idx[idx];
    if (ir->kinds[idx] == IRK_Jmp) {
        append_buf_format("jmp .L%u_%u\n", scope, id);
        return 0;
    }
    if (ir->kinds[idx] == IRK_Jcc) {
        append_buf_format("%s .L%u_%u\n", jcc_names[ir->val_idx[idx]], scope, id);
        return 0;
    }

    const NodeIdx val = ir->val_idx[idx];
    NodeIdx def_idx;
    // 定数同士はcmpできないので、ここで判定する
    if (find_stack_def(ir, val) == -1 &&
        search_node_is_val(ir, val, &def_idx) == OK_ConstNum) {
        const NodeIdx literal = ir->kinds[def_idx] == IRK_Mov
            ? ir->left_idx[def_idx] : ir->val_idx[def_idx];
        if (strtoll(str_table_get(literal), NULL, 10) == 0) {
            append_buf_format("jmp .L%u_%u\n", scope, id);
        }
        return 0;
    }

    const enum InstructionType ty = value_type(ir, val);
    char* src = make_operand(ir, val, ty);
    if (src == NULL) {
        return -1;
    }
    append_buf_format("cmp%c $0, %s\n    je .L%u_%u\n",
        convert_irtype_to_suffix(ty), src, scope, id);
    free(src);
    release_dead_reg(ir, val, idx);
    return 0;
}

// 計算系のアセンブリコードを出力
int assemble_calcul_asmcode(const struct Instructions* ir, const NodeIdx idx) {
    save_buf_len();
    if (fmt_attach_size_to_mnemo(ir->kinds[idx], ir->types[idx]) == -1) {
        LOG_ERR("err");
    }
    
    char* mnemo = copy_buf_since_saved_len();

    switch (ir->types[idx]) {
        case IRT_I16:
        case IRT_U16:
        case IRT_I32:
        case IRT_U32:
        case IRT_I64:
        case IRT_U64:
            char size_suffix = convert_irtype_to_suffix(ir->types[idx]);
            char* src1 = make_operand(ir, ir->left_idx[idx], ir->types[idx]);
            char* src2 = make_operand(ir, ir->right_idx[idx], ir->types[idx]);
            if (src1 == NULL || src2 == NULL) {
                free(src1);
                free(src2);
                free(mnemo);
                return -1;
            }
            // 左辺がここで最後なら、そのレジスタを結果に使い回せる。
            // 右辺は `mov 左辺, dst` で壊さないよう、dstを決めた後で解放する
            release_dead_reg(ir, ir->left_idx[idx], idx);
            int dst_reg = bind_reg_to_val_idx(ir->val_idx[idx]);
            if (dst_reg == -1) {
                LOG_ERR("レジスタが足りません(stackへの退避は未実装)");
                free(src1);
                free(src2);
                free(mnemo);
                return -1;
            }
            const char* dst = get_x64_register_txt(dst_reg, convert_irtype_to_opsize(ir->types[idx]));
            if (convert_irtype_to_opsize(ir->types[idx]) == DQ &&
                src2[0] == '$' && !is_imm32(src2)) {
                // 32bitを超える即値は、別のレジスタに入れて使う
                const char* tmp = dst_reg == 0 ? "%rcx" : "%rax";
                if (strcmp(src1, dst) != 0) {
                    append_buf_format("movq %s, %s\n   ", src1, dst);
                }
                append_buf_format("pushq %s\n   movq %s, %s\n   ", tmp, src2, tmp);
                append_buf_format("%s %s, %s\n   popq %s\n", mnemo, tmp, dst, tmp);
            } else if (strcmp(src1, dst) == 0) {
                append_buf_format("%s %s, %s\n", mnemo, src2, dst);
            } else {
                append_buf_format(get_x64_calcul_fmt(), size_suffix, src1, dst, mnemo, src2, dst);
            }
            release_dead_reg(ir, ir->right_idx[idx], idx);
            release_dead_reg(ir, ir->val_idx[idx], idx);
            free(src1);
            free(src2);
            break;
        default:
            LOG_ERR("mada");
    }
    free(mnemo);
    return 0;
}

int assemble_one_operand_asmcode(const struct Instructions* ir, const NodeIdx idx) {
    // 戻り値より狭い値や16bit以下の値(定数以外)は、符号に合わせて拡張して返す
    const NodeIdx val = ir->left_idx[idx];
    if (ir->kinds[idx] == IRK_Ret) {
        const enum InstructionType val_ty = value_type(ir, val);
        const int val_size = resolve_ty_byte(convert_irtype_to_opsize(val_ty));
        const int ret_size = resolve_ty_byte(convert_irtype_to_opsize(ir->types[idx]));
        NodeIdx def_idx;
        if ((val_size < ret_size || val_size < 4) &&
            (find_stack_def(ir, val) != -1 ||
             search_node_is_val(ir, val, &def_idx) != OK_ConstNum)) {
            char* src = make_operand(ir, val, val_ty);
            if (src == NULL) {
                return -1;
            }
            append_buf_format("%s %s, %s\n    leave\n    ret\n", extend_mnemo(val_ty), src,
                val_ty == IRT_U32 ? "%eax" : "%rax");
            free(src);
            return 0;
        }
    }

    // 16bit以下の定数は、32bitの`mov`で返す
    enum InstructionType use_ty = ir->types[idx];
    if (ir->kinds[idx] == IRK_Ret && resolve_ty_byte(convert_irtype_to_opsize(use_ty)) < 4) {
        use_ty = IRT_I32;
        char* imm = make_operand(ir, val, ir->types[idx]);
        if (imm == NULL) {
            return -1;
        }
        append_buf_format("movl %s, %%eax\n    leave\n    ret\n", imm);
        free(imm);
        return 0;
    }

    char* dst = make_operand(ir, val, use_ty);
    if (dst == NULL) {
        return -1;
    }

    int dst_reg = find_reg_idx_by_val_idx(val);
    enum OpSize size = convert_irtype_to_opsize(use_ty);

    const char* result = get_x64_register_txt(0, size);


    if (dst_reg != 0) {
        char size_suffix = convert_irtype_to_suffix(use_ty);
        append_buf_format(get_x64_mov_fmt(), size_suffix, dst, result);
        push_space_for_buf();
    }

    if (ir->kinds[idx] == IRK_Ret) {
        // インデントを挿入
        append_buf_format("leave\n    ret\n");
        free(dst);
        return 0;
    }
    append_buf_format(one_operand_fmt, get_x64_mnemonic_txt(ir->kinds[idx]), result);
    free(dst);
    return 0;
}

// IRK_Mem: 元の値(right_idx)をスタックに書き込む
int assemble_stack_var_code(const struct Instructions* ir, const NodeIdx idx) {
    const int is_static = ir->types[idx] == IRT_STATIC;
    if (!is_static && ir->types[idx] != IRT_STACK) {
        LOG_ERR("未対応のメモリ領域です: %d", ir->types[idx]);
        return -1;
    }
    const NodeIdx src_val = ir->right_idx[idx];
    const enum InstructionType ty = value_type(ir, src_val);
    const char size_suffix = convert_irtype_to_suffix(ty);
    const int offset = is_static ? 0 : stack_offset(ir, idx);

    char* src = make_operand(ir, src_val, ty);
    if (src == NULL) {
        return -1;
    }

    if (find_stack_def(ir, src_val) != -1 ||
        ((ty == IRT_I64 || ty == IRT_U64) &&
            src[0] == '$' && !is_imm32(src))) {
        // メモリ同士の mov はできないので、レジスタを一時的に使う
        const int tmp = bind_reg_to_val_idx(ir->val_idx[idx]);
        if (tmp == -1) {
            LOG_ERR("レジスタが足りません");
            free(src);
            return -1;
        }
        const char* reg = get_x64_register_txt(tmp, convert_irtype_to_opsize(ty));
        if ((ty == IRT_I64 || ty == IRT_U64) &&
            src[0] == '$' && !is_imm32(src)) {
            append_buf_format("movabsq %s, %s\n", src, reg);
        } else {
            append_buf_format(get_x64_mov_fmt(), size_suffix, src, reg);
        }
        push_space_for_buf();
        if (is_static) {
            append_buf_format("mov%c %s, .Lhexl_static+%u(%%rip)\n",
                size_suffix, reg, ir->left_idx[idx]);
        } else {
            append_buf_format(assign_stack_fmt, size_suffix, reg, offset);
        }
        release_reg_by_val_idx(ir->val_idx[idx]);
    } else if (is_static) {
        append_buf_format("mov%c %s, .Lhexl_static+%u(%%rip)\n",
            size_suffix, src, ir->left_idx[idx]);
    } else {
        append_buf_format(assign_stack_fmt, size_suffix, src, offset);
    }
    free(src);
    release_dead_reg(ir, src_val, idx);
    return 0;
}


// 1行出力する
static int emit_line(struct AsmGen*restrict self, const char*restrict format, ...) {
    char line[BUF_SIZE];
    va_list args;
    va_start(args, format);
    vsnprintf(line, sizeof(line), format, args);
    va_end(args);
    if (append_buf_format("    %s\n", line) == -1 || push_asmcode_to_stack(self) == -1) {
        return -1;
    }
    return 0;
}

#define EMIT(...) do { if (emit_line(self, __VA_ARGS__) == -1) return -1; } while (0)

static const char* reg64(const int reg) {
    return x64_register_map[DQ][reg];
}

static int assemble_load(struct AsmGen*restrict self, const struct Instructions*restrict ir, const NodeIdx idx) {
    const int reg = bind_reg_to_val_idx(ir->val_idx[idx]);
    if (reg == -1) {
        LOG_ERR("レジスタが足りません");
        return -1;
    }
    const enum InstructionType ty = ir->types[idx];
    const char* dst = x64_register_map[convert_irtype_to_opsize(ty)][reg];
    const char suffix = convert_irtype_to_suffix(ty);
    const uint32_t base = ir->left_idx[idx];
    const int offset = (int)ir->right_idx[idx];
    const int static_mem = find_static_def(ir, base);

    if (base & IR_INDIRECT) {
        EMIT("movq %d(%%rbp), %%%s", -(int)(base & ~IR_INDIRECT), reg64(reg));
        EMIT("mov%c %d(%%%s), %%%s", suffix, offset, reg64(reg), dst);
    } else if (static_mem != -1) {
        const uint64_t target = (uint64_t)ir->left_idx[static_mem] + ir->right_idx[idx];
        if (target > INT32_MAX) {
            LOG_ERR("静的領域のオフセットが大きすぎます");
            return -1;
        }
        EMIT("mov%c .Lhexl_static+%u(%%rip), %%%s", suffix,
            (uint32_t)target, dst);
    } else {
        EMIT("mov%c %d(%%rbp), %%%s", suffix, offset - (int)base, dst);
    }
    release_dead_reg(ir, ir->val_idx[idx], idx);
    return 0;
}

// `$n`の形で、`mov`の即値としてメモリに直接書ける値なら1
// `movq`の即値は32bitを符号拡張するので、収まらない値はレジスタを経由する
static int is_imm32(const char* src) {
    if (src[0] != '$') {
        return 0;
    }
    const long long value = strtoll(src + 1, NULL, 10);
    return value >= INT32_MIN && value <= INT32_MAX;
}

// フラグを立てる命令を出力。作業用のレジスタに左辺を入れて計算する
int assemble_flags_asmcode(struct AsmGen*restrict self, const struct Instructions*restrict ir, const NodeIdx idx) {
    const NodeIdx left = ir->left_idx[idx];
    const NodeIdx right = ir->right_idx[idx];
    const enum InstructionType ty = ir->types[idx];
    const enum OpSize size = convert_irtype_to_opsize(ty);
    const char suffix = convert_irtype_to_suffix(ty);
    const char* mnemo = ir->kinds[idx] == IRK_AddFlags ? "add"
        : ir->kinds[idx] == IRK_MulFlags ? "imul" : "cmp";
    char* l = make_operand(ir, left, ty);
    char* r = make_operand(ir, right, ty);
    if (l == NULL || r == NULL) {
        free(l);
        free(r);
        return -1;
    }
    release_dead_reg(ir, left, idx);
    const int reg = bind_reg_to_val_idx(ir->val_idx[idx]);
    if (reg == -1) {
        LOG_ERR("レジスタが足りません(stackへの退避は未実装)");
        free(l);
        free(r);
        return -1;
    }
    char dst[8];
    snprintf(dst, sizeof(dst), "%%%s", x64_register_map[size][reg]);
    if (strcmp(l, dst) != 0) {
        EMIT("mov%c %s, %s", suffix, l, dst);
    }
    if (size == DQ && r[0] == '$' && !is_imm32(r)) {
        // 32bitを超える即値は、別のレジスタに入れて使う。`pop`はフラグを変えない
        const int tmp = reg == 0 ? 1 : 0;
        EMIT("pushq %%%s", reg64(tmp));
        EMIT("movq %s, %%%s", r, reg64(tmp));
        EMIT("%sq %%%s, %s", mnemo, reg64(tmp), dst);
        EMIT("popq %%%s", reg64(tmp));
    } else {
        EMIT("%s%c %s, %s", mnemo, suffix, r, dst);
    }
    free(l);
    free(r);
    release_dead_reg(ir, right, idx);
    release_dead_reg(ir, ir->val_idx[idx], idx);
    return 0;
}

static int assemble_store(struct AsmGen*restrict self, const struct Instructions*restrict ir, const NodeIdx idx) {
    const NodeIdx val = ir->right_idx[idx];
    const enum InstructionType val_ty = value_type(ir, val);
    char* src = make_operand(ir, val, val_ty);
    if (src == NULL) {
        return -1;
    }
    const enum InstructionType ty = ir->types[idx];
    const char suffix = convert_irtype_to_suffix(ty);
    const uint32_t base = ir->val_idx[idx];
    const int offset = (int)ir->left_idx[idx];
    const int static_mem = find_static_def(ir, base);

    // 即値はそのまま書き込む。それ以外はraxを壊す前にrcxへ符号拡張で移す
    const int imm = is_imm32(src);
    const char* operand = src;
    char reg[8];
    if (!imm) {
        EMIT("pushq %%rcx");
        const char* extend = src[0] == '$' ? "movq" : extend_mnemo(val_ty);
        EMIT("%s %s, %%%s", extend, src,
            src[0] != '$' && val_ty == IRT_U32 ? "ecx" : "rcx");
        snprintf(reg, sizeof(reg), "%%%s",
            x64_register_map[convert_irtype_to_opsize(ty)][1]);
        operand = reg;
    }

    if (base & IR_INDIRECT) {
        // 書き込み先のアドレスを置くためにraxを退避する
        EMIT("pushq %%rax");
        EMIT("movq %d(%%rbp), %%rax", -(int)(base & ~IR_INDIRECT));
        EMIT("mov%c %s, %d(%%rax)", suffix, operand, offset);
        EMIT("popq %%rax");
    } else if (static_mem != -1) {
        const uint64_t target = (uint64_t)ir->left_idx[static_mem] + ir->left_idx[idx];
        if (target > INT32_MAX) {
            LOG_ERR("静的領域のオフセットが大きすぎます");
            return -1;
        }
        if (!imm) {
            EMIT("mov%c %s, .Lhexl_static+%u(%%rip)", suffix, operand,
                (uint32_t)target);
        } else {
            EMIT("mov%c %s, .Lhexl_static+%u(%%rip)", suffix, src,
                (uint32_t)target);
        }
    } else {
        EMIT("mov%c %s, %d(%%rbp)", suffix, operand, offset - (int)base);
    }
    if (!imm) {
        EMIT("popq %%rcx");
    }
    free(src);
    release_dead_reg(ir, val, idx);
    return 0;
}

// IRK_Addr: `mut`変数の置き場所のアドレス
static int assemble_addr(struct AsmGen*restrict self, const struct Instructions*restrict ir, const NodeIdx idx) {
    const int reg = bind_reg_to_val_idx(ir->val_idx[idx]);
    if (reg == -1) {
        LOG_ERR("レジスタが足りません");
        return -1;
    }
    EMIT("leaq %d(%%rbp), %%%s", -(int)ir->left_idx[idx], reg64(reg));
    release_dead_reg(ir, ir->val_idx[idx], idx);
    return 0;
}

// IRK_LoadPtr: ポインタの値はレジスタにある
static int assemble_load_ptr(struct AsmGen*restrict self, const struct Instructions*restrict ir, const NodeIdx idx) {
    const NodeIdx ptr = ir->left_idx[idx];
    const int src = find_reg_idx_by_val_idx(ptr);
    if (src == -1) {
        LOG_ERR("ポインタがレジスタにありません: %u", ptr);
        return -1;
    }
    release_dead_reg(ir, ptr, idx);
    const int reg = bind_reg_to_val_idx(ir->val_idx[idx]);
    if (reg == -1) {
        LOG_ERR("レジスタが足りません");
        return -1;
    }
    const enum InstructionType ty = ir->types[idx];
    EMIT("mov%c (%%%s), %%%s", convert_irtype_to_suffix(ty), reg64(src),
        x64_register_map[convert_irtype_to_opsize(ty)][reg]);
    release_dead_reg(ir, ir->val_idx[idx], idx);
    return 0;
}

// IRK_StorePtr: raxにアドレス、rcxに値を置いて書き込む
static int assemble_store_ptr(struct AsmGen*restrict self, const struct Instructions*restrict ir, const NodeIdx idx) {
    const NodeIdx ptr = ir->val_idx[idx];
    const NodeIdx val = ir->right_idx[idx];
    const int ptr_reg = find_reg_idx_by_val_idx(ptr);
    if (ptr_reg == -1) {
        LOG_ERR("ポインタがレジスタにありません: %u", ptr);
        return -1;
    }
    const enum InstructionType val_ty = value_type(ir, val);
    const enum InstructionType ty = ir->types[idx];
    char* src = make_operand(ir, val, val_ty);
    if (src == NULL) {
        return -1;
    }
    EMIT("pushq %%rax");
    EMIT("pushq %%rcx");
    EMIT("pushq %%%s", reg64(ptr_reg));
    const char* extend = src[0] == '$' ? "movq" : extend_mnemo(val_ty);
    EMIT("%s %s, %%%s", extend, src,
        src[0] != '$' && val_ty == IRT_U32 ? "ecx" : "rcx");
    EMIT("popq %%rax");
    EMIT("mov%c %%%s, (%%rax)", convert_irtype_to_suffix(ty),
        x64_register_map[convert_irtype_to_opsize(ty)][1]);
    EMIT("popq %%rcx");
    EMIT("popq %%rax");
    free(src);
    release_dead_reg(ir, val, idx);
    if (val != ptr) {
        release_dead_reg(ir, ptr, idx);
    }
    return 0;
}

static const char* const arg_regs[] = {"rdi", "rsi", "rdx", "rcx", "r8", "r9"};

static int assemble_call(struct AsmGen*restrict self, const struct Instructions*restrict ir, const NodeIdx idx) {
    // 呼び出し先で壊れるので、使用中のレジスタをすべて退避する
    int saved[64];
    int saved_len = 0;
    for (int r = 0; r < reg_alloc.reg_room_len; r++) {
        if (reg_alloc.reg_room[r] == RS_InUsed && reg_alloc.reg_idx_bind[r] != -1) {
            saved[saved_len++] = r;
            EMIT("pushq %%%s", reg64(r));
        }
    }
    // callの時点でrspを16バイト境界にする
    const int pad = saved_len % 2;
    if (pad) {
        EMIT("subq $8, %%rsp");
    }

    // 引数を一旦積んでから引数のレジスタに降ろすので、レジスタ同士が上書きし合わない
    const NodeIdx argc = ir->right_idx[idx];
    const NodeIdx first = idx - argc;
    for (NodeIdx i = first; i < idx; i++) {
        const uint32_t v = ir->left_idx[i];
        if (ir->kinds[i] == IRK_ArgAddr) {
            if (v & IR_INDIRECT) {
                EMIT("pushq %d(%%rbp)", -(int)(v & ~IR_INDIRECT));
            } else {
                EMIT("pushq %%rbp");
                EMIT("subq $%u, (%%rsp)", v);
            }
            continue;
        }
        const int reg = find_reg_idx_by_val_idx(v);
        if (find_stack_def(ir, v) == -1 && reg != -1) {
            EMIT("pushq %%%s", reg64(reg));
        } else {
            char* src = make_operand(ir, v, value_type(ir, v));
            if (src == NULL) {
                return -1;
            }
            EMIT("pushq %s", src);
            free(src);
        }
    }
    for (NodeIdx i = argc; i-- > 0;) {
        EMIT("popq %%%s", arg_regs[i]);
    }
    EMIT("call %s", str_table_get(ir->left_idx[idx]));

    // 退避したレジスタと重ならないように、引数を解放する前に確保する
    const NodeIdx val = ir->val_idx[idx];
    if (val != UINT32_MAX) {
        const int dst = bind_reg_to_val_idx(val);
        if (dst == -1) {
            LOG_ERR("レジスタが足りません");
            return -1;
        }
        EMIT("movq %%rax, %%%s", reg64(dst));
    }
    if (pad) {
        EMIT("addq $8, %%rsp");
    }
    for (int i = saved_len; i-- > 0;) {
        EMIT("popq %%%s", reg64(saved[i]));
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

// 比較の条件の名前
static const char* cond_name(const enum InstructionKind k, const int is_unsigned) {
    if (is_unsigned) {
        switch (k) {
            case IRK_Lt: return "b";
            case IRK_Gt: return "a";
            case IRK_Le: return "be";
            case IRK_Ge: return "ae";
            default: break;
        }
    }
    switch (k) {
        case IRK_Lt: return "l";
        case IRK_Gt: return "g";
        case IRK_Le: return "le";
        case IRK_Ge: return "ge";
        case IRK_Ne: return "ne";
        default: return "e";
    }
}

// `push`は32bitを超える即値を積めないので、raxを経由する
static int emit_push(struct AsmGen* self, const char* src) {
    if (src[0] != '$' || is_imm32(src)) {
        EMIT("pushq %s", src);
        return 0;
    }
    EMIT("subq $8, %%rsp");
    EMIT("pushq %%rax");
    EMIT("movq %s, %%rax", src);
    EMIT("movq %%rax, 8(%%rsp)");
    EMIT("popq %%rax");
    return 0;
}

// idiv, divはrdx:raxを割り、商をrax、余りをrdxに入れるので、使うレジスタをすべて退避する
static int emit_div(struct AsmGen* self, const enum InstructionType ty,
    const char* left, const char* right, const int dst, const int remainder) {
    const enum OpSize size = convert_irtype_to_opsize(ty);
    EMIT("pushq %%rax");
    EMIT("pushq %%rcx");
    EMIT("pushq %%rdx");
    // どちらの値がrax, rcx, rdxにあっても壊れないように、一旦積んでから降ろす
    if (emit_push(self, right) == -1 || emit_push(self, left) == -1) {
        return -1;
    }
    EMIT("popq %%rax");
    EMIT("popq %%rcx");
    if (is_unsigned_ty(ty)) {
        // 符号なしは上位を0にする
        EMIT("xorl %%edx, %%edx");
        EMIT("div%c %%%s", convert_irtype_to_suffix(ty), x64_register_map[size][1]);
    } else {
        EMIT("%s", size == DQ ? "cqo" : size == DD ? "cdq" : "cwd");
        EMIT("idiv%c %%%s", convert_irtype_to_suffix(ty), x64_register_map[size][1]);
    }
    if (remainder) {
        EMIT("mov%c %%%s, %%%s", convert_irtype_to_suffix(ty),
            x64_register_map[size][2], x64_register_map[size][0]);
    }
    EMIT("popq %%rdx");
    EMIT("popq %%rcx");
    if (dst == 0) {
        EMIT("addq $8, %%rsp");
        return 0;
    }
    EMIT("mov%c %%%s, %%%s", convert_irtype_to_suffix(ty),
        x64_register_map[size][0], x64_register_map[size][dst]);
    EMIT("popq %%rax");
    return 0;
}

// `dst`の値を`count`ビットずらす。ビット数はclに置く
static int emit_shift(struct AsmGen* self, const enum InstructionType ty,
    const char* mnemo, const char* count, const int dst) {
    const enum OpSize size = convert_irtype_to_opsize(ty);
    const char suffix = convert_irtype_to_suffix(ty);
    EMIT("pushq %%rax");
    EMIT("pushq %%rcx");
    EMIT("pushq %s", count);
    EMIT("pushq %%%s", reg64(dst));
    EMIT("popq %%rax");
    EMIT("popq %%rcx");
    EMIT("%s%c %%cl, %%%s", mnemo, suffix, x64_register_map[size][0]);
    EMIT("popq %%rcx");
    if (dst == 0) {
        EMIT("addq $8, %%rsp");
        return 0;
    }
    EMIT("mov%c %%%s, %%%s", suffix, x64_register_map[size][0], x64_register_map[size][dst]);
    EMIT("popq %%rax");
    return 0;
}

// `push`に書ける形にする。レジスタは64bitの名前にする
static void push_operand(const struct Instructions* ir, const NodeIdx val,
    const char* src, char* out, const size_t out_len) {
    const int reg = find_reg_idx_by_val_idx(val);
    if (find_stack_def(ir, val) == -1 && reg != -1) {
        snprintf(out, out_len, "%%%s", reg64(reg));
    } else {
        snprintf(out, out_len, "%s", src);
    }
}

// 割り算、シフト、比較のアセンブリコードを出力
int assemble_operator_asmcode(struct AsmGen*restrict self, const struct Instructions*restrict ir, const NodeIdx idx) {
    const enum InstructionKind k = ir->kinds[idx];
    const int is_compare = k >= IRK_Eq;
    const NodeIdx left = ir->left_idx[idx];
    const NodeIdx right = ir->right_idx[idx];
    // 比較は比べる値の幅、それ以外は結果の幅で計算する
    const enum InstructionType ty = is_compare ? value_type(ir, left) : ir->types[idx];
    if (!is_compare && ty == IRT_I8) {
        LOG_ERR("charの計算はできません");
        return -1;
    }
    const enum OpSize size = convert_irtype_to_opsize(ty);
    const char suffix = convert_irtype_to_suffix(ty);
    char* l = make_operand(ir, left, ty);
    char* r = make_operand(ir, right,
        k == IRK_Shl || k == IRK_Shr ? value_type(ir, right) : ty);
    if (l == NULL || r == NULL) {
        free(l);
        free(r);
        return -1;
    }
    char l64[BUF_SIZE / 2];
    char r64[BUF_SIZE / 2];
    push_operand(ir, left, l, l64, sizeof(l64));
    push_operand(ir, right, r, r64, sizeof(r64));

    release_dead_reg(ir, left, idx);
    const int reg = bind_reg_to_val_idx(ir->val_idx[idx]);
    if (reg == -1) {
        LOG_ERR("レジスタが足りません(stackへの退避は未実装)");
        free(l);
        free(r);
        return -1;
    }
    char dst[8];
    snprintf(dst, sizeof(dst), "%%%s", x64_register_map[size][reg]);

    int result = 0;
    if (k == IRK_Div || k == IRK_Mod) {
        result = emit_div(self, ty, l64, r64, reg, k == IRK_Mod);
    } else {
        if (strcmp(l, dst) != 0) {
            EMIT("mov%c %s, %s", suffix, l, dst);
        }
        if (k == IRK_Shl || k == IRK_Shr) {
            const char* mnemo = k == IRK_Shl ? "sal"
                : is_unsigned_ty(ty) ? "shr" : "sar";
            if (r[0] == '$') {
                EMIT("%s%c $%lld, %s", mnemo, suffix,
                    strtoll(r + 1, NULL, 10) & (size == DQ ? 63 : 31), dst);
            } else {
                result = emit_shift(self, ty, mnemo, r64, reg);
            }
        } else {
            if (r[0] == '$' && !is_imm32(r)) {
                // 32bitを超える即値は、別のレジスタに入れてから比べる
                const int tmp = reg == 0 ? 1 : 0;
                EMIT("pushq %%%s", reg64(tmp));
                EMIT("movq %s, %%%s", r, reg64(tmp));
                EMIT("cmpq %%%s, %s", reg64(tmp), dst);
                EMIT("popq %%%s", reg64(tmp));
            } else {
                EMIT("cmp%c %s, %s", suffix, r, dst);
            }
            EMIT("set%s %%%s", cond_name(k, is_unsigned_ty(ty)), x64_register_map[DB][reg]);
            // 上位は0になるので、64bitの値としても使える
            EMIT("movzbl %%%s, %%%s", x64_register_map[DB][reg], x64_register_map[DD][reg]);
        }
    }
    free(l);
    free(r);
    release_dead_reg(ir, right, idx);
    release_dead_reg(ir, ir->val_idx[idx], idx);
    return result;
}

int assemble_struct_code(struct AsmGen*restrict self, const struct Instructions*restrict ir, const NodeIdx idx) {
    switch (ir->kinds[idx]) {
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
            EMIT("movq %%%s, %d(%%rbp)", arg_regs[ir->right_idx[idx]], -(int)ir->left_idx[idx]);
            return 0;
        case IRK_Call:
            return assemble_call(self, ir, idx);
        case IRK_END_FUNC:
            EMIT("leave");
            EMIT("ret");
            return 0;
        default:
            // IRK_Arg, IRK_ArgAddr は IRK_Call でまとめて出力する
            return 0;
    }
}
