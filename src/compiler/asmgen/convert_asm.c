/*
*  ssaをGASのx64アセンブリコードに変換する
*/

#include <limits.h>
#include <stdarg.h>

#include "asmgen.h"
#include "ssa.h"

#include "x64/x64.h"
#include "reg_alloc/reg_alloc.h"
#include "assemble/assemble.h"


int convert_ssa_to_asmcode(
    struct AsmGen* self,
    const struct Instructions* ir
) {
    // 使えるレジスタを設定
    init_reg_allocator(16);

    for (uint32_t i = 0; i < ir->ir_len; i++) {
        switch (ir->kinds[i]) {
            case IRK_Label:
                save_buf_len();
                fmt_label_asmcode(ir->left_idx[i]);
                push_asmcode_to_stack(self);
                break;
            case IRK_Add:
            case IRK_Sub:
            case IRK_Mul:
            case IRK_Div:
                assemble_calcul_asmcode(ir, i);
                break;
            case IRK_Mov:
                assemble_mov_asmcode(ir, i);
                break;
            default:
                LOG_ERR("mada");
        }
    }

    return 0;
}
