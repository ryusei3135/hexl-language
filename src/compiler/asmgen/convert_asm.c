/*
*  ssaをGASのx64アセンブリコードに変換する
*/

#include <limits.h>
#include <stdarg.h>

#include "asmgen.h"
#include "ssa.h"
#include "ir.h"
#include "asmgen_common.h"


int convert_ssa_to_asmcode(
    struct AsmGen* self,
    const struct Instructions* ir
) {
    init_reg_allocator(16);
    reserv_reg(4);
    reserv_reg(5);
    uint32_t stack_count = 0;
    int func_count = -1;

    for (uint32_t i = 0; i < ir->ir_len; i++) {
        switch (ir->kinds[i]) {
            case IRK_Label:
                func_count++;
                stack_count = 0;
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
                push_space_for_buf();
                assemble_mov_asmcode(ir, i);
                push_asmcode_to_stack(self);
                break;
            case IRK_Ret:
                push_space_for_buf();
                assemble_one_operand_asmcode(ir, i);
                push_asmcode_to_stack(self);
                break;
            case IRK_END_FUNC:
                append_buf_format(stack_frame_end());
                push_asmcode_to_stack(self);
                break;
            case IRK_Mem:
                if (ir->types[i] == IRT_STACK) {
                    push_space_for_buf();
                    stack_count += resolve_ty_byte(ir->stack_frame[func_count][ir->left_idx[i]]);
                    if (assemble_stack_var_code(ir, i, -(int)stack_count) == -1)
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
