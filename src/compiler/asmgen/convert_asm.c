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
            case IRK_Label: {
                fmt_label_asmcode(ir->left_idx[i]);
                push_asmcode_to_stack(self);
            }
            case IRK_Add:
            case IRK_Sub:
            case IRK_Mul:
            case IRK_Div: {
                //
            }
            case IRK_Mov: {
                StrLen result_len = fmt_attach_size_to_mnemo(ir->kinds[i], ir->types[i]);
                int reg = bind_reg_to_val_idx(ir->val_idx[i]);
            }
        }
    }
}
