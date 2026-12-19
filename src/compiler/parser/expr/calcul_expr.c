/*
*  計算式を処理する関数のファイル
*/


#include "parse.h"
#include "expr.h"


static NodeIdx parse_expr_mul(struct Parser* self);
static NodeIdx parse_expr_val(struct Parser* self);


NodeIdx parse_expr_add(struct Parser* self) {
    NodeIdx left = parse_expr_mul(self);
    if (left == UINT_MAX) {
        return UINT_MAX;
    }

    while (self->idx < self->tkns_len &&
           (GET_TKN_KIND(self) == TK_Plus || GET_TKN_KIND(self) == TK_Minus)) {
        enum TknKind op = GET_TKN_KIND(self);
        self->idx++;
        NodeIdx right = parse_expr_mul(self);
        if (right == UINT_MAX) {
            return UINT_MAX;
        }

        enum NodeKind kind = op == TK_Plus ? Add : Sub;
        left = (NodeIdx)push_nodes(&self->nodes, kind, left, right);
        if (left == UINT_MAX) {
            return UINT_MAX;
        }
    }
    return left;
}

static NodeIdx parse_expr_mul(struct Parser* self) {
    NodeIdx left = parse_expr_val(self);
    if (left == UINT_MAX) {
        return UINT_MAX;
    }

    while (self->idx < self->tkns_len &&
           (GET_TKN_KIND(self) == TK_Asterisk || GET_TKN_KIND(self) == TK_Slash)) {
        enum TknKind op = GET_TKN_KIND(self);
        self->idx++;
        NodeIdx right = parse_expr_val(self);
        if (right == UINT_MAX) {
            return UINT_MAX;
        }

        enum NodeKind kind = op == TK_Asterisk ? Mul : Div;
        left = (NodeIdx)push_nodes(&self->nodes, kind, left, right);
        if (left == UINT_MAX) {
            return UINT_MAX;
        }
    }
    return left;
}

static NodeIdx parse_expr_val(struct Parser* self) {
    if (self->idx >= self->tkns_len) {
        LOG_ERR("式がありません");
        return UINT_MAX;
    }

    switch (GET_TKN_KIND(self)) {
        case TK_Ident: {
            const int val_idx = self->tkns[self->idx].val_idx;
            self->idx++;
            if (val_idx < 0) {
                LOG_ERR("識別子の値がありません");
                return UINT_MAX;
            }
            NodeIdx node = (NodeIdx)push_nodes(&self->nodes, Var, (NodeIdx)val_idx, 0);
            return node == (NodeIdx)UINT_MAX ? UINT_MAX : node;
        }
        case TK_NumLiteral: {
            const int val_idx = self->tkns[self->idx].val_idx;
            self->idx++;
            if (val_idx < 0) {
                LOG_ERR("数値リテラルの値がありません");
                return UINT_MAX;
            }
            NodeIdx node = (NodeIdx)push_nodes(&self->nodes, NumLiteral, (NodeIdx)val_idx, 0);
            return node == (NodeIdx)UINT_MAX ? UINT_MAX : node;
        }
        case TK_LParen: {
            self->idx++;
            NodeIdx expr = parse_expr_add(self);
            if (expr == UINT_MAX) {
                return UINT_MAX;
            }
            if (self->idx >= self->tkns_len || GET_TKN_KIND(self) != TK_RParen) {
                LOG_ERR(")がありません");
                return UINT_MAX;
            }
            self->idx++;
            return expr;
        }
        default:
            LOG_ERR("式として使えないトークンです %s", TK_NAME[GET_TKN_KIND(self)]);
            return UINT_MAX;
    }
}