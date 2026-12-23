/*
*  パーサーで作ったノードをssaに変換するメインのコード
*/

#include "ir.h"
#include "ssa.h"


// `gen_expr`関数の戻り値がエラーならエラーを返す
#define TRY_GEN_EXPR(func)\
    if ((func) < 0) {\
        LOG_ERR("IR ERR -> %d", (func));\
        return (func);\
    }

static int gen_expr(struct IR* self, const NodeIdx ty_idx, const NodeIdx node_idx, NodeIdx* out_value) {
    const struct Nodes* nodes = self->nodes;
    if (node_idx >= (NodeIdx)nodes->node_len) {
        LOG_ERR("ir生成中に無効なノードidxを参照しました: %u", node_idx);
        return ErrOutOfRange;
    }

    if (nodes->kind[node_idx] == NumLiteral) {
        if (self->val_idx_count == UINT32_MAX) {
            LOG_ERR("IRの値idxが上限に達しました");
            return ErrOutOfRange;
        }
        *out_value = make_ty_ir_node(self, ty_idx, IRK_Mov);
        return 0;
    }

    enum InstructionKind ik;
    switch (nodes->kind[node_idx]) {
        case Add: ik = IRK_Add; break;
        case Sub: ik = IRK_Sub; break;
        case Mul: ik = IRK_Mul; break;
        case Div: ik = IRK_Div; break;
        default:
            LOG_ERR("IR生成に対応していないノードです: %d", nodes->kind[node_idx]);
            return -1;
    }

    NodeIdx left_value;
    NodeIdx right_value;
    TRY_GEN_EXPR(gen_expr(self, ty_idx, nodes->left[node_idx], &left_value));
    TRY_GEN_EXPR(gen_expr(self, ty_idx, nodes->right[node_idx], &right_value));

    if (self->val_idx_count == UINT32_MAX) {
        LOG_ERR("IRの値idxが上限に達しました");
        return ErrOutOfRange;
    }

    *out_value = make_ty_ir_node(self, ty_idx, ik);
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
        const NodeIdx stmt_idx = ir->scopes->idxs[idx];
        printf("node idx %d\n", stmt_idx);
        if (stmt_idx >= (NodeIdx)nodes->node_len) {
            LOG_ERR("スコープ内に無効なノードidxがあります: %u", stmt_idx);
            return ErrOutOfRange;
        }

        NodeIdx result;
        switch (nodes->kind[stmt_idx]) {
            case Return:
                TRY_GEN_EXPR(gen_expr(ir, 0, nodes->left[stmt_idx], &result));
                if (push_ssa_ir(
                        &ir->ssa, IRK_Ret, IRT_I32, result, 0, 0) == -1) {
                    LOG_ERR("IR命令の追加に失敗しました");
                    return -1;
                }
                break;
            case DefAllVar:
                TRY_GEN_EXPR(gen_expr(ir, nodes->kind[stmt_idx], nodes->right[stmt_idx], &result));
                break;
            default:
                LOG_ERR("IR生成に対応していない文ノードです: %d",
                    nodes->kind[stmt_idx]);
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