#include "assemble.h"
#include "asmgen.h"


void assemble_mov_asmcode(const struct Instructions* ir, const NodeIdx idx) {
    StrLen result_len = fmt_attach_size_to_mnemo(ir->kinds[idx], ir->types[idx]);
    int reg = bind_reg_to_val_idx(ir->val_idx[idx]);
    // スペースを挿入
    push_space_for_buf();

    // オペランドを作成する
    switch (ir->left_idx[idx]) {
        case IRT_I32:
        case IRT_I64: {
            fmt_numliteral_val(ir->left_idx[idx]);
            push_comma_for_buf();
            push_space_for_buf();
        }
    }

    fmt_register(reg);
    push_line_for_buf();
}