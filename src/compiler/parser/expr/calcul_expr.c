/*
*  計算式を処理する関数のファイル
*/


#include "parse.h"
#include "expr.h"


static NodeIdx parse_expr_mul(struct Parser* self);
static NodeIdx parse_expr_val(struct Parser* self);


NodeIdx parse_expr_add(struct Parser* self) {
    NodeIdx left = parse_expr_mul(self);
    if (left == UINT32_MAX) {
        return UINT32_MAX;
    }

    const struct Tkn* token = current_tkn(self);
    while (token != NULL &&
           (token->kind == TK_Plus || token->kind == TK_Minus)) {
        enum TknKind op = token->kind;
        next_tkn(self);
        NodeIdx right = parse_expr_mul(self);
        if (right == UINT32_MAX) {
            return UINT32_MAX;
        }

        enum NodeKind kind = op == TK_Plus ? Add : Sub;
        left = (NodeIdx)push_nodes(&self->nodes, kind, left, right);
        if (left == UINT32_MAX) {
            return UINT32_MAX;
        }
        token = current_tkn(self);
    }
    return left;
}

static NodeIdx parse_expr_mul(struct Parser* self) {
    NodeIdx left = parse_expr_val(self);
    if (left == UINT32_MAX) {
        return UINT32_MAX;
    }

    const struct Tkn* token = current_tkn(self);
    while (token != NULL &&
           (token->kind == TK_Asterisk || token->kind == TK_Slash)) {
        enum TknKind op = token->kind;
        next_tkn(self);
        NodeIdx right = parse_expr_val(self);
        if (right == UINT32_MAX) {
            return UINT32_MAX;
        }

        enum NodeKind kind = op == TK_Asterisk ? Mul : Div;
        left = (NodeIdx)push_nodes(&self->nodes, kind, left, right);
        if (left == UINT32_MAX) {
            return UINT32_MAX;
        }
        token = current_tkn(self);
    }
    return left;
}

static NodeIdx parse_expr_val(struct Parser* self) {
    const struct Tkn* token = current_tkn(self);
    if (token == NULL) {
        LOG_ERR("式がありません");
        return UINT32_MAX;
    }

    switch (token->kind) {
        case TK_Ident: {
            const int val_idx = token->val_idx;
            next_tkn(self);
            if (val_idx < 0) {
                LOG_ERR("識別子の値がありません");
                return UINT32_MAX;
            }
            NodeIdx node = (NodeIdx)push_nodes(&self->nodes, Var, (NodeIdx)val_idx, UINT32_MAX);
            return node == (NodeIdx)UINT32_MAX ? UINT32_MAX : node;
        }
        case TK_NumLiteral: {
            const int val_idx = token->val_idx;
            next_tkn(self);
            if (val_idx < 0) {
                LOG_ERR("数値リテラルの値がありません");
                return UINT32_MAX;
            }
            NodeIdx node = (NodeIdx)push_nodes(&self->nodes, NumLiteral, (NodeIdx)val_idx, UINT32_MAX);
            return node == (NodeIdx)UINT32_MAX ? UINT32_MAX : node;
        }
        case TK_LParen: {
            next_tkn(self);
            NodeIdx expr = parse_expr_add(self);
            if (expr == UINT32_MAX) {
                return UINT32_MAX;
            }
            token = current_tkn(self);
            if (token == NULL || token->kind != TK_RParen) {
                LOG_ERR(")がありません");
                return UINT32_MAX;
            }
            next_tkn(self);
            return expr;
        }
        default:
            LOG_ERR("式として使えないトークンです %s", TK_NAME[token->kind]);
            return UINT32_MAX;
    }
}