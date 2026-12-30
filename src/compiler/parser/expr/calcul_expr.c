/*
*  計算式を処理する関数のファイル
*/


#include "parse.h"
#include "expr.h"


static NodeIdx parse_expr_mul(struct Parser* self);
static NodeIdx parse_expr_val(struct Parser* self);

// 次の行の差し込み位置`(expr:expr)*`は呼び出しの`(`ではない
static int is_hole_ahead(const struct Parser* self) {
    const size_t i = self->idx;
    return i + 2 < self->tkns_len && self->tkns[i + 1].kind == TK_Ident &&
        strcmp(str_table_get(self->tkns[i + 1].val_idx), "expr") == 0 &&
        self->tkns[i + 2].kind == TK_Colon;
}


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
            // 連結のメンバーを展開中なら、引数は呼び出し元の式に置き換える
            const NodeIdx arg = chain_arg((NodeIdx)val_idx);
            if (arg != UINT32_MAX) {
                return arg;
            }
            // `Data<int> { field: value }` か `func<int>(args)`
            if (self->idx < self->tkns_len && GET_TKN_KIND(self) == TK_LAngleBracket) {
                const NodeIdx args = parse_generic_args(self);
                advance_tkn(self);
                const NodeIdx ty = (NodeIdx)push_nodes(&self->nodes, GenericTy, (NodeIdx)val_idx, args);
                if (self->idx < self->tkns_len && GET_TKN_KIND(self) == TK_LParen) {
                    return parse_call_args(self, ty);
                }
                return parse_struct_lit(self, ty);
            }
            // `obj.field` `obj.method()` `Struct::func()`
            if (self->idx < self->tkns_len && GET_TKN_KIND(self) == TK_Dot) {
                next_tkn(self);
                return parse_member(self, (NodeIdx)val_idx, FieldGet);
            }
            if (self->idx < self->tkns_len && GET_TKN_KIND(self) == TK_ColonColon) {
                next_tkn(self);
                return parse_member(self, (NodeIdx)val_idx, PathGet);
            }
            NodeIdx node = (NodeIdx)push_nodes(&self->nodes, Var, (NodeIdx)val_idx, UINT32_MAX);
            // `func(args)` (inline関数の呼び出し)
            if (self->idx < self->tkns_len && GET_TKN_KIND(self) == TK_LParen && !is_hole_ahead(self)) {
                return parse_call_args(self, node);
            }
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
        // `&name`
        case TK_Amp: {
            next_tkn(self);
            token = current_tkn(self);
            TryNull(token);
            if (token->kind != TK_Ident) {
                LOG_ERR("`&`の後には変数の名前が必要です %s", TK_NAME[token->kind]);
                return UINT32_MAX;
            }
            NodeIdx name = (NodeIdx)token->val_idx;
            next_tkn(self);
            // 連結のメンバーの引数なら、呼び出し元の変数を指す
            const NodeIdx arg = chain_arg(name);
            if (arg != UINT32_MAX) {
                if (self->nodes.kind[arg] != Var) {
                    LOG_ERR("`&`は変数にだけ使えます");
                    return UINT32_MAX;
                }
                name = self->nodes.left[arg];
            }
            return (NodeIdx)push_nodes(&self->nodes, AddrOf, name, UINT32_MAX);
        }
        // `[ptr]`
        case TK_LBracket: {
            next_tkn(self);
            const NodeIdx ptr = parse_expr_add(self);
            if (ptr == UINT32_MAX) {
                return UINT32_MAX;
            }
            token = current_tkn(self);
            if (token == NULL || token->kind != TK_RBracket) {
                LOG_ERR("]がありません");
                return UINT32_MAX;
            }
            next_tkn(self);
            return (NodeIdx)push_nodes(&self->nodes, Deref, ptr, UINT32_MAX);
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

// `obj.` か `Struct::` の後ろを読む。`(`が続けば呼び出し
NodeIdx parse_member(struct Parser* self, const NodeIdx obj_idx, const enum NodeKind kind) {
    const struct Tkn* token = current_tkn(self);
    TryNull(token);
    if (token->kind != TK_Ident) {
        LOG_ERR("`.`や`::`の後には名前が必要です %s", TK_NAME[token->kind]);
        exit(1);
    }
    const NodeIdx member =
        (NodeIdx)push_nodes(&self->nodes, kind, obj_idx, (NodeIdx)token->val_idx);
    advance_tkn(self);
    if (self->idx >= self->tkns_len || GET_TKN_KIND(self) != TK_LParen) {
        if (kind == PathGet) {
            LOG_ERR("`::`は関数の呼び出しにだけ使えます");
            exit(1);
        }
        return member;
    }
    return parse_call_args(self, member);
}

NodeIdx parse_generic_call(struct Parser* self, const NodeIdx name_idx) {
    const NodeIdx type_args = parse_generic_args(self);
    advance_tkn(self);
    const NodeIdx callee = (NodeIdx)push_nodes(&self->nodes, GenericTy, name_idx, type_args);
    const struct Tkn* t = current_tkn(self);
    TryNull(t);
    if (t->kind != TK_LParen) {
        LOG_ERR("`(`がありません %s", TK_NAME[t->kind]);
        exit(1);
    }
    return parse_call_args(self, callee);
}

NodeIdx parse_call_args(struct Parser* self, const NodeIdx callee) {
    const struct Tkn* token;
    advance_tkn(self);

    // 入れ子の呼び出しがあっても範囲が連続するように、一旦ここに集める
    struct Scopes args;
    if (init_scopes(&args) == -1) {
        exit(1);
    }
    for (;;) {
        token = current_tkn(self);
        TryNull(token);
        if (token->kind == TK_RParen) {
            advance_tkn(self);
            break;
        }
        if (args.len > 0) {
            if (token->kind != TK_Comma) {
                LOG_ERR("`,`がありません %s", TK_NAME[token->kind]);
                exit(1);
            }
            advance_tkn(self);
        }
        const NodeIdx arg = parse_expr_add(self);
        if (arg == UINT32_MAX || push_scopes(&args, arg) < 0) {
            exit(1);
        }
    }
    const int args_node = push_scope_node(self, &args);
    del_scopes(&args);
    return (NodeIdx)push_nodes(&self->nodes, CallExpr, callee, (NodeIdx)args_node);
}
