#include "../asmgen_common.h"
#include "ir.h"
#include "asmgen.h"


static const char* one_operand_fmt = "%s %s\n";

// `mem_idx` の IRK_Mem 命令が確保した場所の、rbpからのオフセット
static int stack_offset(const struct Instructions* ir, const NodeIdx mem_idx) {
    int func = -1;
    int offset = 0;
    for (NodeIdx i = 0; i <= mem_idx; i++) {
        if (ir->kinds[i] == IRK_Label) {
            func++;
            offset = 0;
        } else if (ir->kinds[i] == IRK_Mem) {
            offset -= resolve_ty_byte(ir->stack_frame[func][ir->left_idx[i]]);
        }
    }
    return offset;
}

// 値 `val` がスタック上の変数なら、その IRK_Mem 命令の位置を返す。違えば -1
static int find_stack_def(const struct Instructions* ir, const NodeIdx val) {
    for (NodeIdx i = 0; i < ir->ir_len; i++) {
        if (ir->kinds[i] == IRK_Mem && ir->val_idx[i] == val) {
            return (int)i;
        }
    }
    return -1;
}

// 値の型を、それを定義した命令から取得する。スタック変数は元の値の型
static enum InstructionType value_type(const struct Instructions* ir, const NodeIdx val) {
    const int mem = find_stack_def(ir, val);
    if (mem != -1) {
        return value_type(ir, ir->right_idx[mem]);
    }
    NodeIdx def_idx;
    search_node_is_val(ir, val, &def_idx);
    return ir->types[def_idx];
}

// `use_ty` は値を使う命令の型。エラーはNULLを返す
static char* make_operand(const struct Instructions* ir, const NodeIdx idx, const enum InstructionType use_ty) {
    NodeIdx instruction_idx;
    save_buf_len();

    const int mem = find_stack_def(ir, idx);
    if (mem != -1) {
        // スタックより大きいサイズで読むと隣の変数まで読んでしまう
        if (resolve_ty_byte(resolve_ty_opsize(use_ty)) >
            resolve_ty_byte(resolve_ty_opsize(value_type(ir, idx)))) {
            LOG_ERR("型のサイズが合いません");
            return NULL;
        }
        append_buf_format("%d(%%rbp)", stack_offset(ir, mem));
        return copy_buf_since_saved_len();
    }
    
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
                if (ir->right_idx[i] == val) return 1;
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
            char* src1 = make_operand(ir, ir->left_idx[idx], ir->types[idx]);
            char* src2 = make_operand(ir, ir->right_idx[idx], ir->types[idx]);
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
    // i32の値(定数以外)をi64で返すときは、符号拡張する
    const NodeIdx val = ir->left_idx[idx];
    if (ir->kinds[idx] == IRK_Ret && ir->types[idx] == IRT_I64 &&
        value_type(ir, val) == IRT_I32) {
        NodeIdx def_idx;
        if (find_stack_def(ir, val) != -1 ||
            search_node_is_val(ir, val, &def_idx) != OK_ConstNum) {
            char* src = make_operand(ir, val, IRT_I32);
            if (src == NULL) {
                return -1;
            }
            append_buf_format("movslq %s, %%rax\n    leave\n    ret\n", src);
            free(src);
            return 0;
        }
    }

    char* dst = make_operand(ir, ir->left_idx[idx], ir->types[idx]);
    if (dst == NULL) {
        return -1;
    }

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

// IRK_Mem: 元の値(right_idx)をスタックに書き込む
int assemble_stack_var_code(const struct Instructions* ir, const NodeIdx idx) {
    const NodeIdx src_val = ir->right_idx[idx];
    const enum InstructionType ty = value_type(ir, src_val);
    const char size_suffix = convert_irtype_to_suffix(ty);
    const int offset = stack_offset(ir, idx);

    char* src = make_operand(ir, src_val, ty);
    if (src == NULL) {
        return -1;
    }

    if (find_stack_def(ir, src_val) != -1) {
        // メモリ同士の mov はできないので、レジスタを一時的に使う
        const int tmp = bind_reg_to_val_idx(ir->val_idx[idx]);
        if (tmp == -1) {
            LOG_ERR("レジスタが足りません");
            free(src);
            return -1;
        }
        const char* reg = get_x64_register_txt(tmp, convert_irtype_to_opsize(ty));
        append_buf_format(get_x64_mov_fmt(), size_suffix, src, reg);
        push_space_for_buf();
        append_buf_format(assign_stack_fmt, size_suffix, reg, offset);
        release_reg_by_val_idx(ir->val_idx[idx]);
    } else {
        append_buf_format(assign_stack_fmt, size_suffix, src, offset);
    }
    free(src);
    release_dead_reg(ir, src_val, idx);
    return 0;
}
