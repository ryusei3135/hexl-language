#include "assemble.h"
#include "asmgen.h"



static const char* make_operand(const struct Instructions* ir, const NodeIdx idx) {
    switch (search_node_is_val(ir, idx)) {
        case OK_ConstNum:
            fmt_numliteral_val(ir->val_idx[idx]);
            return copy_buf_since_saved_len();
        case OK_Idx: {
            int reg = find_reg_idx_by_val_idx(idx);
            if (reg == -1) {
                LOG_ERR("stackはまだ未実装 idx -> %d", idx);
                exit(1);
            }
            return get_x64_register_txt(reg, convert_irtype_to_opsize(ir->types[idx]));
        }
    }

    LOG_ERR("条件がはみ出した");
    exit(1);
}

void assemble_mov_asmcode(const struct Instructions* ir, const NodeIdx idx) {
    save_buf_len();
    fmt_attach_size_to_mnemo(ir->kinds[idx], ir->types[idx]);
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

// 計算系のアセンブリコードを出力
void assemble_calcul_asmcode(const struct Instructions* ir, const NodeIdx idx) {
    save_buf_len();
    const char* mnemo = get_fmt_attach_size_to_mnemo(ir->kinds[idx], ir->types[idx]);
    push_space_for_buf();

    switch (ir->types[idx]) {
        case IRT_I32:
        case IRT_I64:
            char size_suffix = convert_irtype_to_suffix(ir->types[idx]);
            const char* src1 = make_operand(ir, ir->left_idx[idx]);
            const char* src2 = make_operand(ir, ir->right_idx[idx]);
            int dst_reg = bind_reg_to_val_idx(idx);
            const char* dst = get_x64_register_txt(dst_reg, convert_irtype_to_opsize(ir->types[idx]));
            append_buf_format(get_x64_calcul_fmt(), size_suffix, src1, dst, mnemo, src2, dst);
            break;
        default:
            LOG_ERR("mada");
    }
}