/*
*  ssaをGASのx64アセンブリコードに変換する
*/

#include <limits.h>
#include <stdarg.h>

#include "asmgen.h"
#include "ssa.h"
#include "ir.h"
#include "asmgen_common.h"


// 公開するアセンブリコードの生成
int convert_global_def_asmcode(struct AsmGen* self, const struct Instructions* ir) {
    if (ir->global_list_len == 0) {
        return 0;
    }
    int result;

    const NodeIdx* list = ir->global_def_list;

    for (uint32_t idx = 0; idx < ir->global_list_len; idx++) {
        if ((result = append_buf_format(".globl %s\n", str_table_get(list[idx]))) < 0) {
            return result;
        }
    }

    return push_asmcode_to_stack(self);
}

int convert_ssa_to_asmcode(
    struct AsmGen* self,
    const struct Instructions* ir
) {
    init_reg_allocator(16);
    reserv_reg(4);
    reserv_reg(5);

    for (uint32_t i = 0; i < ir->ir_len; i++) {
        switch (ir->kinds[i]) {
            case IRK_Label:
                fmt_label_asmcode(ir->left_idx[i]);
                printf("%d sf\n", ir->right_idx[i]);
                append_buf_format(stack_frame_start(), ir->right_idx[i]);
                push_asmcode_to_stack(self);
                if (ir->types[i] == IRT_FUNC) {
                    init_reg_allocator(16);
                    reserv_reg(4);
                    reserv_reg(5);
                }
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
            case IRK_Mov:
                // 定数は使う側で即値として埋め込むので、命令もレジスタも不要
                break;
            case IRK_Ret:
                push_space_for_buf();
                if (assemble_one_operand_asmcode(ir, i) == -1)
                    return -1;
                push_asmcode_to_stack(self);
                break;
            case IRK_END_FUNC:
                append_buf_format(stack_frame_end());
                push_asmcode_to_stack(self);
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

    return 0;
}
