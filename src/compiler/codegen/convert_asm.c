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
int convert_global_def_asmcode(struct AsmGen* self, const struct Instructions* ir) {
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

// 生成する対象が、機械語の場合、idxとoffsetを登録
static inline void record_func_and_label(
    struct AsmGen* self, 
    const struct Instructions* ir, 
    const uint32_t idx,
    const enum EmitCodeKind emit_kind
) {
    // アセンブリコードを生成
    if (emit_kind == EK_AsmCode) {
        // 関数の先頭でなければジャンプ先。`.L`で始まるので関数名と重ならない
        if (ir->types[idx] != IRT_FUNC) {
            append_buf_format(".L%u_%u:\n", ir->right_idx[idx], ir->left_idx[idx]);
            push_asmcode_to_stack(self);
            return;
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
        // 関数のidxを登録
        add_func_idx_info(self, idx);
    }
}

int convert_ssa_to_asmcode(
    struct AsmGen* self,
    const struct Instructions* ir,
    const enum EmitCodeKind emit_kind
) {
    init_reg_allocator(16);
    reserve_fixed_regs();

    for (uint32_t i = 0; i < ir->ir_len; i++) {
        switch (ir->kinds[i]) {
            case IRK_Label:
                // ラベルの情報を登録
                record_func_and_label(self, ir, i, emit_kind);
                break;
            case IRK_Add:
            case IRK_Sub:
            case IRK_Mul:
            case IRK_Div:
                push_space_for_buf();
                if (assemble_calcul_asmcode(ir, i) == -1)
                    return -1;
                push_asmcode_to_stack(self);
                break;
            case IRK_Jmp:
            case IRK_JmpIf:
                push_space_for_buf();
                if (assemble_jmp_code(ir, i) == -1)
                    return -1;
                push_asmcode_to_stack(self);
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

    push_asmcode_to_heap(self, self->stack_asmcode, self->stack_code_len);
    printf("書き込み:\n %s\n\n", self->asm_code);

    switch (emit_kind) {
        case EK_ByteCodeElfX64:
            // elfヘッダを作成
            const struct Elf64_Ehdr ehdr = gen_elf_header();
            char* ehdr_code = make_ehdr_bytecode(&ehdr);
            push_hdr_byte_code(self, ehdr_code, sizeof(ehdr));
            // elfプログラムヘッダを作成
            const struct Elf64_Phdr phdr = gen_elf_phdr(self->asm_code_len + 64 + 56);
            char* phdr_code = make_phdr_bytecode(&phdr);
            push_hdr_byte_code(self, phdr_code, sizeof(phdr));
        case EK_AsmCode:
            break;
    }

    return 0;
}
