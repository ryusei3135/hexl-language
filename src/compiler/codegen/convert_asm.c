/*
*  ssaをGASのx64アセンブリコードに変換する
*/

#include <limits.h>
#include <stdarg.h>

#include "asmgen.h"
#include "ssa.h"
#include "ir.h"
#include "asmgen_common.h"


#include "../../objfmt/objfmt.h"


// 公開するアセンブリコードの生成
int convert_global_def_asmcode(
    struct AsmGen *restrict self,
    const struct Instructions *restrict ir
) {
    if (ir->global_list_len == 0) {
        return 0;
    }
    const NodeIdx* list = ir->global_def_list;

    for (uint32_t idx = 0; idx < ir->global_list_len; idx++) {
        if (append_buf_format(".globl %s\n", str_table_get(list[idx])) == -1 ||
            push_asmcode_to_stack(self) == -1) {
            return -1;
        }
    }

    return 0;
}

// rsp, rbpと、呼び出し元に保存の義務がある rbx, r12-r15 は使わない
static void reserve_fixed_regs(void) {
    reserv_reg(3);
    reserv_reg(4);
    reserv_reg(5);
    for (int r = 12; r <= 15; r++) {
        reserv_reg(r);
    }
}

// 1行をそのまま出力する。長さに制限がないように`buf`は通さない
static int emit_raw_line(struct AsmGen* self, const char* line) {
    if (push_asmcode_to_heap(self, self->stack_asmcode, self->stack_code_len) != 0) {
        return -1;
    }
    self->stack_code_len = 0;
    return push_asmcode_to_heap(self, "    ", 4) != 0 ||
        push_asmcode_to_heap(self, line, strlen(line)) != 0 ||
        push_asmcode_to_heap(self, "\n", 1) != 0 ? -1 : 0;
}

// オペランドに割り当てる順。`rax`は戻り値などで直接書くことが多いので最後
static const int asm_reg_order[] = {1, 2, 8, 9, 10, 11, 6, 7, 0};

static uint32_t asm_block_begin(const struct Instructions* ir, uint32_t idx) {
    while (ir->kinds[idx] != IRK_AsmBegin) {
        idx--;
    }
    return idx;
}

// ブロックの行に`reg`が直接書かれていれば1
static int asm_uses_reg(const struct Instructions* ir, const uint32_t begin, const int reg) {
    for (uint32_t i = begin + 1; ir->kinds[i] != IRK_AsmEnd; i++) {
        if (ir->kinds[i] != IRK_Asm) {
            continue;
        }
        const char* line = str_table_get(ir->left_idx[i]);
        for (int s = 0; s <= DQ; s++) {
            char name[8];
            snprintf(name, sizeof(name), "%%%s", x64_register_map[s][reg]);
            if (strstr(line, name) != NULL) {
                return 1;
            }
        }
    }
    return 0;
}

// オペランドのレジスタ番号。足りなければ -1
static int asm_operand_reg(const struct Instructions* ir, const uint32_t operand) {
    const uint32_t begin = asm_block_begin(ir, operand);
    // 即値はレジスタを使わないので数えない
    uint32_t nth = 0;
    for (uint32_t i = begin + 1; i < operand; i++) {
        nth += ir->val_idx[i] != ASM_IMM;
    }
    for (size_t i = 0; i < sizeof(asm_reg_order) / sizeof(asm_reg_order[0]); i++) {
        if (!asm_uses_reg(ir, begin, asm_reg_order[i]) && nth-- == 0) {
            return asm_reg_order[i];
        }
    }
    LOG_ERR("inline asm: オペランドに使えるレジスタが足りません");
    return -1;
}

// オペランドをレジスタに読み込む行(`store`なら書き戻す行)
int asm_operand_move(const struct Instructions* ir, const uint32_t operand,
    const int store, char* out, const size_t cap) {
    // 即値は読み込みも書き戻しもない
    if (ir->val_idx[operand] == ASM_IMM) {
        return 1;
    }
    const int reg = asm_operand_reg(ir, operand);
    if (reg < 0) {
        return -1;
    }
    const enum InstructionType ty = ir->types[operand];
    const char* name = x64_register_map[convert_irtype_to_opsize(ty)][reg];
    const char suffix = convert_irtype_to_suffix(ty);
    if (store) {
        snprintf(out, cap, "mov%c %%%s, -%u(%%rbp)", suffix, name, ir->left_idx[operand]);
    } else {
        snprintf(out, cap, "mov%c -%u(%%rbp), %%%s", suffix, ir->left_idx[operand], name);
    }
    return 0;
}

// 行の中の`%1`などをレジスタ名にする。戻り値は呼び出し側でfreeする。失敗でNULL
char* asm_expand_line(const struct Instructions* ir, const uint32_t idx) {
    const char* line = str_table_get(ir->left_idx[idx]);
    const uint32_t begin = asm_block_begin(ir, idx);
    // `%1`(2文字)が置き換わる先は、長くても`$`と64bitの数値
    char* out = malloc(strlen(line) * 16 + 1);
    if (out == NULL) {
        return NULL;
    }
    size_t len = 0;
    while (*line != '\0') {
        if (line[0] != '%' || line[1] < '0' || line[1] > '9') {
            out[len++] = *line++;
            continue;
        }
        size_t n = 1;
        while (line[n] >= '0' && line[n] <= '9') {
            n++;
        }
        uint32_t op = begin + 1;
        while (ir->kinds[op] == IRK_AsmOperand) {
            const char* name = str_table_get(ir->right_idx[op]);
            if (strlen(name) == n && memcmp(name, line, n) == 0) {
                break;
            }
            op++;
        }
        if (ir->kinds[op] != IRK_AsmOperand) {
            LOG_ERR("inline asm: 指定されていないオペランドがあります: %s",
                str_table_get(ir->left_idx[idx]));
            free(out);
            return NULL;
        }
        if (ir->val_idx[op] == ASM_IMM) {
            const char* imm = str_table_get(ir->left_idx[op]);
            if (strlen(imm) > 24) {
                LOG_ERR("inline asm: 数値が長すぎます: %s", imm);
                free(out);
                return NULL;
            }
            len += (size_t)sprintf(out + len, "$%s", imm);
        } else {
            const int reg = asm_operand_reg(ir, op);
            if (reg < 0) {
                free(out);
                return NULL;
            }
            len += (size_t)sprintf(out + len, "%%%s",
                x64_register_map[convert_irtype_to_opsize(ir->types[op])][reg]);
        }
        line += n;
    }
    out[len] = '\0';
    return out;
}

// `asm`ブロックの前後で、使用中のレジスタを退避・復元する。
// 値がレジスタに残ったまま次の文に進むことがあるため
static int assemble_inline_asm_code(
    struct AsmGen *restrict self,
    const struct Instructions *restrict ir,
    const uint32_t idx
) {
    int saved[64];
    int saved_len = 0;
    for (int r = 0; r < reg_alloc.reg_room_len; r++) {
        if (reg_alloc.reg_room[r] == RS_InUsed && reg_alloc.reg_idx_bind[r] != -1) {
            saved[saved_len++] = r;
        }
    }
    char line[64];
    if (ir->kinds[idx] == IRK_AsmBegin) {
        for (int i = 0; i < saved_len; i++) {
            snprintf(line, sizeof(line), "pushq %%%s", x64_register_map[DQ][saved[i]]);
            if (emit_raw_line(self, line) != 0) return -1;
        }
        // rspは16バイト境界のままにする
        return saved_len % 2 ? emit_raw_line(self, "subq $8, %rsp") : 0;
    }
    if (ir->kinds[idx] == IRK_AsmOperand) {
        const int r = asm_operand_move(ir, idx, 0, line, sizeof(line));
        return r != 0 ? (r > 0 ? 0 : -1) : emit_raw_line(self, line);
    }
    if (ir->kinds[idx] == IRK_Asm) {
        char* expanded = asm_expand_line(ir, idx);
        if (expanded == NULL) return -1;
        const int r = emit_raw_line(self, expanded);
        free(expanded);
        return r;
    }
    for (uint32_t op = asm_block_begin(ir, idx) + 1; ir->kinds[op] == IRK_AsmOperand; op++) {
        const int r = asm_operand_move(ir, op, 1, line, sizeof(line));
        if (r < 0 || (r == 0 && emit_raw_line(self, line) != 0)) return -1;
    }
    if (saved_len % 2 && emit_raw_line(self, "addq $8, %rsp") != 0) return -1;
    for (int i = saved_len; i-- > 0;) {
        snprintf(line, sizeof(line), "popq %%%s", x64_register_map[DQ][saved[i]]);
        if (emit_raw_line(self, line) != 0) return -1;
    }
    return 0;
}

// 生成する対象が、機械語の場合、idxとoffsetを登録
static inline int record_func_and_label(
    struct AsmGen *restrict self,
    const struct Instructions *restrict ir,
    const uint32_t idx,
    const enum EmitCodeKind emit_kind
) {
    // アセンブリコードを生成
    if (emit_kind == EK_AsmCode) {
        // 関数の先頭でなければジャンプ先。`.L`で始まるので関数名と重ならない
        if (ir->types[idx] != IRT_FUNC) {
            append_buf_format(".L%u_%u:\n", ir->right_idx[idx], ir->left_idx[idx]);
            push_asmcode_to_stack(self);
            return 0;
        }
        fmt_label_asmcode(ir->left_idx[idx]);
        append_buf_format(stack_frame_start(), ir->right_idx[idx]);
        push_asmcode_to_stack(self);
        if (ir->types[idx] == IRT_FUNC) {
            init_reg_allocator(16);
            reserve_fixed_regs();
        }
    }
    // 機械語を生成 
    else {
        if (assemble_label_bytecode(self, ir, idx) == -1) {
            return -1;
        }
        if (ir->types[idx] == IRT_FUNC) {
            init_reg_allocator(16);
            reserve_fixed_regs();
        }
    }
    return 0;
}

// ELFヘッダとプログラムヘッダを作成
static int make_elf_headers(struct AsmGen* self, const int has_static_data) {
    const struct Elf64_Ehdr ehdr = gen_elf_header();
    if (push_hdr_byte_code(self, make_ehdr_bytecode(&ehdr), sizeof(ehdr)) != 0) {
        return -1;
    }
    struct Elf64_Phdr phdr = gen_elf_phdr(sizeof(ehdr) + sizeof(struct Elf64_Phdr) + self->asm_code_len);
    if (has_static_data) {
        phdr.p_flags |= 2;
    }
    return push_hdr_byte_code(self, make_phdr_bytecode(&phdr), sizeof(phdr)) != 0 ? -1 : 0;
}

static int append_static_data(
    struct AsmGen* self,
    const uint32_t static_sizes
) {
    if (static_sizes == 0) {
        return self->static_fixup_len == 0 ? 0 : -1;
    }
    if (self->asm_code_len > UINT32_MAX - 7u) {
        LOG_ERR("コードが大きすぎます");
        return -1;
    }

    static const char zeros[256] = {0};
    while (self->asm_code_len % 8 != 0) {
        if (push_asmcode_to_heap(self, zeros, 1) < 0) {
            return -1;
        }
    }
    const uint32_t data_start = (uint32_t)self->asm_code_len;
    if (static_sizes > UINT32_MAX - data_start) {
        LOG_ERR("実行イメージが大きすぎます");
        return -1;
    }

    for (uint32_t i = 0; i < self->static_fixup_len; i++) {
        const struct StaticFixup* fixup = &self->static_fixups[i];
        if (fixup->target_off >= static_sizes ||
            fixup->disp_pos > self->asm_code_len ||
            sizeof(int32_t) > self->asm_code_len - fixup->disp_pos ||
            fixup->next_pos > self->asm_code_len) {
            LOG_ERR("静的領域参照のIRが不正です");
            return -1;
        }
        const int64_t disp = (int64_t)data_start + fixup->target_off - fixup->next_pos;
        if (disp < INT32_MIN || disp > INT32_MAX) {
            LOG_ERR("静的領域への相対オフセットが大きすぎます");
            return -1;
        }
        const uint32_t encoded = (uint32_t)(int32_t)disp;
        for (unsigned byte = 0; byte < sizeof(encoded); byte++) {
            self->asm_code[fixup->disp_pos + byte] = (char)(encoded >> (byte * 8));
        }
    }

    uint32_t remaining = static_sizes;
    while (remaining > 0) {
        const size_t chunk = remaining < sizeof(zeros) ? remaining : sizeof(zeros);
        if (push_asmcode_to_heap(self, zeros, chunk) < 0) {
            return -1;
        }
        remaining -= (uint32_t)chunk;
    }
    return 0;
}

int convert_ssa_to_asmcode(
    struct AsmGen *restrict self,
    const struct IR *restrict ir,
    const enum EmitCodeKind emit_kind
) {
    const struct Instructions* ssa = &ir->ssa;
    init_reg_allocator(16);
    reserve_fixed_regs();

    if (emit_kind == EK_AsmCode && ir->static_sizes != 0) {
        if (append_buf_format(".comm .Lhexl_static, %u, 8\n", ir->static_sizes) < 0 ||
            push_asmcode_to_stack(self) < 0) {
            return -1;
        }
    }

    // エントリポイントはコードの先頭
    if (emit_kind == EK_ByteCodeElfX64 && assemble_start_bytecode(self) == -1) {
        return -1;
    }

    for (uint32_t i = 0; i < ssa->ir_len; i++) {
        diag_set(ssa->spans[i]);
        // ラベル以外の機械語はまとめて処理する
        if (emit_kind == EK_ByteCodeElfX64 && ssa->kinds[i] != IRK_Label) {
            if (assemble_bytecode(self, ssa, i) == -1)
                return -1;
            continue;
        }
        switch (ssa->kinds[i]) {
            case IRK_Label:
                // ラベルの情報を登録
                if (record_func_and_label(self, ssa, i, emit_kind) == -1)
                    return -1;
                break;
            case IRK_Add:
            case IRK_Sub:
            case IRK_Mul:
                push_space_for_buf();
                if (assemble_calcul_asmcode(ssa, i) == -1)
                    return -1;
                push_asmcode_to_stack(self);
                break;
            case IRK_Div:
            case IRK_Mod:
            case IRK_Shl:
            case IRK_Shr:
            case IRK_Eq:
            case IRK_Lt:
            case IRK_Gt:
            case IRK_Le:
            case IRK_Ge:
            case IRK_Ne:
                if (assemble_operator_asmcode(self, ssa, i) == -1)
                    return -1;
                break;
            case IRK_CmpFlags:
            case IRK_AddFlags:
            case IRK_MulFlags:
                if (assemble_flags_asmcode(self, ssa, i) == -1)
                    return -1;
                break;
            case IRK_Jcc:
            case IRK_Jmp:
            case IRK_JmpIf:
                push_space_for_buf();
                if (assemble_jmp_code(ssa, i) == -1)
                    return -1;
                push_asmcode_to_stack(self);
                break;
            case IRK_AsmBegin:
            case IRK_AsmOperand:
            case IRK_AsmEnd:
            case IRK_Asm:
                if (assemble_inline_asm_code(self, ssa, i) == -1)
                    return -1;
                break;
            case IRK_Mov:
                // 定数は使う側で即値として埋め込むので、命令もレジスタも不要
                break;
            case IRK_Ret:
                push_space_for_buf();
                if (assemble_one_operand_asmcode(ssa, i) == -1)
                    return -1;
                push_asmcode_to_stack(self);
                break;
            case IRK_Addr:
            case IRK_LoadPtr:
            case IRK_StorePtr:
            case IRK_Load:
            case IRK_Store:
            case IRK_Param:
            case IRK_Arg:
            case IRK_ArgAddr:
            case IRK_Call:
            case IRK_END_FUNC:
                if (assemble_struct_code(self, ssa, i) == -1)
                    return -1;
                break;
            case IRK_Mem:
                if (ssa->types[i] == IRT_STACK || ssa->types[i] == IRT_STATIC) {
                    push_space_for_buf();
                    if (assemble_stack_var_code(ssa, i) == -1)
                        return -1;
                    push_asmcode_to_stack(self);
                } else {
                    LOG_ERR("未対応");
                }
                break;
            default:
                LOG_ERR("mada %d", ssa->kinds[i]);
        }
    }

    diag_set((struct Span){0});
    if (emit_kind == EK_ByteCodeElfX64) {
        if (append_static_data(self, ir->static_sizes) < 0 || link_bytecode(self, ssa) == -1) {
            return -1;
        }
        return make_elf_headers(self, ir->static_sizes != 0);
    }

    push_asmcode_to_heap(self, self->stack_asmcode, self->stack_code_len);
    printf("書き込み:\n %s\n\n", self->asm_code);

    return 0;
}
