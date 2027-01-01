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

// 連続する`asm`の行の前後で、使用中のレジスタを退避・復元する。
// 値がレジスタに残ったまま次の文に進むことがあるため
static int assemble_inline_asm_code(
    struct AsmGen *restrict self,
    const struct Instructions *restrict ir,
    const uint32_t idx
) {
    const int first = idx == 0 || ir->kinds[idx - 1] != IRK_Asm;
    const int last = idx + 1 >= ir->ir_len || ir->kinds[idx + 1] != IRK_Asm;
    int saved[64];
    int saved_len = 0;
    for (int r = 0; r < reg_alloc.reg_room_len; r++) {
        if (reg_alloc.reg_room[r] == RS_InUsed && reg_alloc.reg_idx_bind[r] != -1) {
            saved[saved_len++] = r;
        }
    }
    char line[32];
    if (first) {
        for (int i = 0; i < saved_len; i++) {
            snprintf(line, sizeof(line), "pushq %%%s", x64_register_map[DQ][saved[i]]);
            if (emit_raw_line(self, line) != 0) return -1;
        }
        // rspは16バイト境界のままにする
        if (saved_len % 2 && emit_raw_line(self, "subq $8, %rsp") != 0) return -1;
    }
    if (emit_raw_line(self, str_table_get(ir->left_idx[idx])) != 0) return -1;
    if (last) {
        if (saved_len % 2 && emit_raw_line(self, "addq $8, %rsp") != 0) return -1;
        for (int i = saved_len; i-- > 0;) {
            snprintf(line, sizeof(line), "popq %%%s", x64_register_map[DQ][saved[i]]);
            if (emit_raw_line(self, line) != 0) return -1;
        }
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
static int make_elf_headers(struct AsmGen* self) {
    const struct Elf64_Ehdr ehdr = gen_elf_header();
    if (push_hdr_byte_code(self, make_ehdr_bytecode(&ehdr), sizeof(ehdr)) != 0) {
        return -1;
    }
    const struct Elf64_Phdr phdr = gen_elf_phdr(sizeof(ehdr) + sizeof(struct Elf64_Phdr) + self->asm_code_len);
    return push_hdr_byte_code(self, make_phdr_bytecode(&phdr), sizeof(phdr)) != 0 ? -1 : 0;
}

int convert_ssa_to_asmcode(
    struct AsmGen *restrict self,
    const struct Instructions *restrict ir,
    const enum EmitCodeKind emit_kind
) {
    init_reg_allocator(16);
    reserve_fixed_regs();

    // エントリポイントはコードの先頭
    if (emit_kind == EK_ByteCodeElfX64 && assemble_start_bytecode(self) == -1) {
        return -1;
    }

    for (uint32_t i = 0; i < ir->ir_len; i++) {
        diag_set(ir->spans[i]);
        // ラベル以外の機械語はまとめて処理する
        if (emit_kind == EK_ByteCodeElfX64 && ir->kinds[i] != IRK_Label) {
            if (assemble_bytecode(self, ir, i) == -1)
                return -1;
            continue;
        }
        switch (ir->kinds[i]) {
            case IRK_Label:
                // ラベルの情報を登録
                if (record_func_and_label(self, ir, i, emit_kind) == -1)
                    return -1;
                break;
            case IRK_Add:
            case IRK_Sub:
            case IRK_Mul:
                push_space_for_buf();
                if (assemble_calcul_asmcode(ir, i) == -1)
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
                if (assemble_operator_asmcode(self, ir, i) == -1)
                    return -1;
                break;
            case IRK_CmpFlags:
            case IRK_AddFlags:
            case IRK_MulFlags:
                if (assemble_flags_asmcode(self, ir, i) == -1)
                    return -1;
                break;
            case IRK_Jcc:
            case IRK_Jmp:
            case IRK_JmpIf:
                push_space_for_buf();
                if (assemble_jmp_code(ir, i) == -1)
                    return -1;
                push_asmcode_to_stack(self);
                break;
            case IRK_Asm:
                if (assemble_inline_asm_code(self, ir, i) == -1)
                    return -1;
                break;
            case IRK_Mov:
                // 定数は使う側で即値として埋め込むので、命令もレジスタも不要
                break;
            case IRK_Ret:
                push_space_for_buf();
                if (assemble_one_operand_asmcode(ir, i) == -1)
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
                if (assemble_struct_code(self, ir, i) == -1)
                    return -1;
                break;
            case IRK_Mem:
                if (ir->types[i] == IRT_STACK) {
                    push_space_for_buf();
                    if (assemble_stack_var_code(ir, i) == -1)
                        return -1;
                    push_asmcode_to_stack(self);
                } else {
                    LOG_ERR("未対応");
                }
                break;
            default:
                LOG_ERR("mada %d", ir->kinds[i]);
        }
    }

    diag_set((struct Span){0});
    if (emit_kind == EK_ByteCodeElfX64) {
        if (link_bytecode(self, ir) == -1) {
            return -1;
        }
        return make_elf_headers(self);
    }

    push_asmcode_to_heap(self, self->stack_asmcode, self->stack_code_len);
    printf("書き込み:\n %s\n\n", self->asm_code);

    return 0;
}
