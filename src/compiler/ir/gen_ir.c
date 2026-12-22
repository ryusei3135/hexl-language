/*
*  パーサーで作ったノードをssaに変換するメインのコード
*/

#include "ir.h"
#include "ssa.h"


static int gen_expr(struct IR* ir, const NodeIdx node_idx, NodeIdx* out_value) {
    const struct Nodes* nodes = ir->nodes;
    if (node_idx >= (NodeIdx)nodes->node_len) {
        LOG_ERR("IR生成中に無効なノードidxを参照しました: %u", node_idx);
        return -1;
    }

    if (nodes->kind[node_idx] == NumLiteral) {
        if (ir->val_idx_count == UINT32_MAX) {
            LOG_ERR("IRの値idxが上限に達しました");
            return -1;
        }
        const NodeIdx value = ir->val_idx_count;
        if (push_ssa_ir(
                &ir->ssa, IRK_Mov, IRT_I32, value, nodes->left[node_idx], 0) == -1) {
            LOG_ERR("IR命令の追加に失敗しました");
            return -1;
        }
        ir->val_idx_count++;
        *out_value = value;
        return 0;
    }

    enum InstructionKind instruction_kind;
    switch (nodes->kind[node_idx]) {
        case Add: instruction_kind = IRK_Add; break;
        case Sub: instruction_kind = IRK_Sub; break;
        case Mul: instruction_kind = IRK_Mul; break;
        case Div: instruction_kind = IRK_Div; break;
        default:
            LOG_ERR("IR生成に対応していないノードです: %d", nodes->kind[node_idx]);
            return -1;
    }

    NodeIdx left_value;
    NodeIdx right_value;
    if (gen_expr(ir, nodes->left[node_idx], &left_value) == -1 ||
        gen_expr(ir, nodes->right[node_idx], &right_value) == -1) {
        return -1;
    }
    if (ir->val_idx_count == UINT32_MAX) {
        LOG_ERR("IRの値idxが上限に達しました");
        return -1;
    }

    const NodeIdx value = ir->val_idx_count;
    if (push_ssa_ir(
            &ir->ssa, instruction_kind, IRT_I32,
            value, left_value, right_value) == -1) {
        LOG_ERR("IR命令の追加に失敗しました");
        return -1;
    }
    ir->val_idx_count++;
    *out_value = value;
    return 0;
}

static int gen_scope_expr(struct IR* ir, const NodeIdx scope_node_idx) {
    const struct Nodes* nodes = ir->nodes;
    if (scope_node_idx >= (NodeIdx)nodes->node_len ||
        nodes->kind[scope_node_idx] != ScopeNode) {
        LOG_ERR("関数本体が有効なScopeNodeではありません");
        return -1;
    }

    const NodeIdx start = nodes->left[scope_node_idx];
    const NodeIdx len = nodes->right[scope_node_idx];
    if (start > (NodeIdx)ir->scopes->len ||
        len > (NodeIdx)ir->scopes->len - start) {
        LOG_ERR("スコープの範囲が不正です");
        return -1;
    }

    for (NodeIdx idx = start; idx < start + len; idx++) {
        const NodeIdx statement_idx = ir->scopes->idxs[idx];
        if (statement_idx >= (NodeIdx)nodes->node_len) {
            LOG_ERR("スコープ内に無効なノードidxがあります: %u", statement_idx);
            return -1;
        }

        NodeIdx result;
        switch (nodes->kind[statement_idx]) {
            case Return:
                if (gen_expr(ir, nodes->left[statement_idx], &result) == -1) {
                    return -1;
                }
                if (push_ssa_ir(
                        &ir->ssa, IRK_Ret, IRT_I32, UINT32_MAX, result, 0) == -1) {
                    LOG_ERR("IR命令の追加に失敗しました");
                    return -1;
                }
                break;
            case DefAllVar:
                if (gen_expr(ir, nodes->right[statement_idx], &result) == -1) {
                    return -1;
                }
                break;
            default:
                LOG_ERR("IR生成に対応していない文ノードです: %d",
                    nodes->kind[statement_idx]);
                return -1;
        }
    }
    return 0;
}

int gen_ssa_ir(struct IR* self) {
    if (self == NULL || self->nodes == NULL || self->scopes == NULL ||
        self->func_nodes == NULL) {
        LOG_ERR("self生成に必要なデータがありません");
        return -1;
    }

    for (uint32_t i = 0; i < self->func_nodes->node_len; i++) {
        // 新しいスタックフレームを作成
        if (make_new_stack_frame(&self->ssa) == -1) {
            return -1;
        }
        // ラベルを生成
        int stack_frame_idx = push_ssa_ir(&self->ssa, IRK_Label, IRT_FUNC, 0, self->func_nodes->func_name_idx[i], 0);
        
        if (gen_scope_expr(self, self->func_nodes->body_start[i]) == -1) {
            return -1;
        }

        self->ssa.right_idx[stack_frame_idx] = self->ssa.alloc_len;
    }
    return 0;
}