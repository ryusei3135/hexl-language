#include "assemble.h"
#include "asmgen.h"


static const char* one_operand_fmt = "%s %s\n";
static const char* two_operand_fmt = "%s %s, %s\n";

// エラーはNULLを返す
static const char* make_operand(const struct Instructions* ir, const NodeIdx idx) {
    switch (search_node_is_val(ir, idx)) {
        case OK_ConstNum:
            fmt_numliteral_val(ir->val_idx[idx]);
            return copy_buf_since_saved_len();
        case OK_Idx: {
            int reg = find_reg_idx_by_val_idx(idx);
            if (reg == -1) {
                LOG_ERR("stackはまだ未実装 idx -> %d", idx);
                return NULL;
            }
            return get_x64_register_txt(reg, convert_irtype_to_opsize(ir->types[idx]));
        }
    }

    LOG_ERR("条件がはみ出した");
    return NULL;
}

void assemble_mov_asmcode(const struct Instructions* ir, const NodeIdx idx) {
    save_buf_len();
    if (fmt_attach_size_to_mnemo(ir->kinds[idx], ir->types[idx]) == -1) {
        LOG_ERR("err");
    }
    const char* mnemo = copy_buf_since_saved_len();
    int dst_reg = bind_reg_to_val_idx(idx);

    // オペランドを作成する
    switch (ir->types[idx]) {
        case IRT_I32:
        case IRT_I64:
            fmt_numliteral_val(ir->left_idx[idx]);
            const char* src = copy_buf_since_saved_len();
            const char* dst = get_x64_register_txt(dst_reg, convert_irtype_to_opsize(ir->types[idx]));
            append_buf_format(two_operand_fmt, mnemo, src, dst);
            break;
        default:
            LOG_ERR("未対応の種類: %d\n", ir->kinds[idx]);
    }
}

// 計算系のアセンブリコードを出力
int assemble_calcul_asmcode(const struct Instructions* ir, const NodeIdx idx) {
    save_buf_len();
    if (fmt_attach_size_to_mnemo(ir->kinds[idx], ir->types[idx]) == -1) {
        LOG_ERR("err");
    }
    
    const char* mnemo = copy_buf_since_saved_len();

    switch (ir->types[idx]) {
        case IRT_I32:
        case IRT_I64:
            char size_suffix = convert_irtype_to_suffix(ir->types[idx]);
            const char* src1 = make_operand(ir, ir->left_idx[idx]);
            const char* src2 = make_operand(ir, ir->right_idx[idx]);
            if (src1 == NULL || src2 == NULL) {
                return -1;
            }
            int dst_reg = bind_reg_to_val_idx(idx);
            const char* dst = get_x64_register_txt(dst_reg, convert_irtype_to_opsize(ir->types[idx]));
            append_buf_format(get_x64_calcul_fmt(), size_suffix, src1, dst, mnemo, src2, dst);
            break;
        default:
            LOG_ERR("mada");
    }
    return 0;
}

int assemble_one_operand_asmcode(const struct Instructions* ir, const NodeIdx idx) {
    const char* dst = make_operand(ir, ir->left_idx[idx]);

    int dst_reg = bind_reg_to_val_idx(ir->left_idx[idx]);
    enum OpSize size = convert_irtype_to_opsize(ir->types[idx]);

    const char* result = get_x64_register_txt(0, size);

    if (dst_reg != 0) {
        char size_suffix = convert_irtype_to_suffix(ir->types[idx]);
        append_buf_format(get_x64_mov_fmt(), size_suffix, dst, result);
    }

    if (ir->kinds[idx] == IRK_Ret) {
        append_buf_format("ret\n");
        return 0;
    }
    append_buf_format(one_operand_fmt, get_x64_mnemonic_txt(ir->kinds[idx]), result);
    return 0;
}