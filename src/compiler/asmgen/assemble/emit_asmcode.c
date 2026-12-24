#include "../asmgen_common.h"
#include "asmgen.h"


static const char* one_operand_fmt = "%s %s\n";

// エラーはNULLを返す
static char* make_operand(const struct Instructions* ir, const NodeIdx idx) {
    NodeIdx instruction_idx;
    save_buf_len();
    
    switch (search_node_is_val(ir, idx, &instruction_idx)) {
        case OK_ConstNum:
            fmt_numliteral_val(ir->kinds[instruction_idx] == IRK_Mov
                ? ir->left_idx[instruction_idx]
                : ir->val_idx[instruction_idx]);
            return copy_buf_since_saved_len();
        case OK_Idx: {
            int reg = find_reg_idx_by_val_idx(idx);
            if (reg == -1) {
                LOG_ERR("stackはまだ未実装 idx -> %d", idx);
                return NULL;
            }
            append_buf_format("%s", get_x64_register_txt(
                reg, convert_irtype_to_opsize(ir->types[instruction_idx])));
            return copy_buf_since_saved_len();
        }
    }

    LOG_ERR("条件がはみ出した");
    return NULL;
}

// `val` が `idx` より後の命令で使われるか
static int is_used_after(const struct Instructions* ir, const NodeIdx val, const NodeIdx idx) {
    for (NodeIdx i = idx + 1; i < ir->ir_len; i++) {
        switch (ir->kinds[i]) {
            case IRK_Add:
            case IRK_Sub:
            case IRK_Mul:
            case IRK_Div:
                if (ir->left_idx[i] == val || ir->right_idx[i] == val) return 1;
                break;
            case IRK_Ret:
                if (ir->left_idx[i] == val) return 1;
                break;
            case IRK_Mem:
                if (ir->val_idx[i] == val) return 1;
                break;
            default:
                break;
        }
    }
    return 0;
}

// これ以上使わない値のレジスタを解放する(定数はレジスタを持たない)
void release_dead_reg(const struct Instructions* ir, const NodeIdx val, const NodeIdx idx) {
    if (find_reg_idx_by_val_idx(val) != -1 && !is_used_after(ir, val, idx)) {
        release_reg_by_val_idx(val);
    }
}

// 計算系のアセンブリコードを出力
int assemble_calcul_asmcode(const struct Instructions* ir, const NodeIdx idx) {
    save_buf_len();
    if (fmt_attach_size_to_mnemo(ir->kinds[idx], ir->types[idx]) == -1) {
        LOG_ERR("err");
    }
    
    char* mnemo = copy_buf_since_saved_len();

    switch (ir->types[idx]) {
        case IRT_I32:
        case IRT_I64:
            char size_suffix = convert_irtype_to_suffix(ir->types[idx]);
            char* src1 = make_operand(ir, ir->left_idx[idx]);
            char* src2 = make_operand(ir, ir->right_idx[idx]);
            if (src1 == NULL || src2 == NULL) {
                free(src1);
                free(src2);
                free(mnemo);
                return -1;
            }
            // 左辺がここで最後なら、そのレジスタを結果に使い回せる。
            // 右辺は `mov 左辺, dst` で壊さないよう、dstを決めた後で解放する
            release_dead_reg(ir, ir->left_idx[idx], idx);
            int dst_reg = bind_reg_to_val_idx(ir->val_idx[idx]);
            if (dst_reg == -1) {
                LOG_ERR("レジスタが足りません(stackへの退避は未実装)");
                free(src1);
                free(src2);
                free(mnemo);
                return -1;
            }
            const char* dst = get_x64_register_txt(dst_reg, convert_irtype_to_opsize(ir->types[idx]));
            if (strcmp(src1, dst) == 0) {
                append_buf_format("%s %s, %s\n", mnemo, src2, dst);
            } else {
                append_buf_format(get_x64_calcul_fmt(), size_suffix, src1, dst, mnemo, src2, dst);
            }
            release_dead_reg(ir, ir->right_idx[idx], idx);
            release_dead_reg(ir, ir->val_idx[idx], idx);
            free(src1);
            free(src2);
            break;
        default:
            LOG_ERR("mada");
    }
    free(mnemo);
    return 0;
}

int assemble_one_operand_asmcode(const struct Instructions* ir, const NodeIdx idx) {
    char* dst = make_operand(ir, ir->left_idx[idx]);

    int dst_reg = find_reg_idx_by_val_idx(ir->left_idx[idx]);
    enum OpSize size = convert_irtype_to_opsize(ir->types[idx]);

    const char* result = get_x64_register_txt(0, size);


    if (dst_reg != 0) {
        char size_suffix = convert_irtype_to_suffix(ir->types[idx]);
        append_buf_format(get_x64_mov_fmt(), size_suffix, dst, result);
        push_space_for_buf();
    }

    if (ir->kinds[idx] == IRK_Ret) {
        // インデントを挿入
        append_buf_format("leave\n    ret\n");
        free(dst);
        return 0;
    }
    append_buf_format(one_operand_fmt, get_x64_mnemonic_txt(ir->kinds[idx]), result);
    free(dst);
    return 0;
}

int assemble_stack_var_code(const struct Instructions* ir, const NodeIdx idx, const int offset) {
    // idx は IRK_Mem 命令の位置。val_idx がスタックに置く値のID
    NodeIdx def_idx;
    search_node_is_val(ir, ir->val_idx[idx], &def_idx);
    char* src = make_operand(ir, ir->val_idx[idx]);
    if (src == NULL) {
        return -1;
    }
    const char size_suffix = convert_irtype_to_suffix(ir->types[def_idx]);

    append_buf_format(assign_stack_fmt, size_suffix, src, offset);
    free(src);
    release_dead_reg(ir, ir->val_idx[idx], idx);
    return 0;
}