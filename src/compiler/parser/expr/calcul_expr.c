/*
*  計算式を処理する関数のファイル
*/


#include "parse.h"
#include "expr.h"


static NodeIdx parse_expr_unary(struct Parser* self);
static NodeIdx parse_expr_val(struct Parser* self);

// 次の行の差し込み位置`(expr:expr)*`は呼び出しの`(`ではない
static int is_hole_ahead(const struct Parser* self) {
    const size_t i = self->idx;
    return i + 2 < self->tkns_len && self->tkns[i + 1].kind == TK_Ident &&
        strcmp(str_table_get(self->tkns[i + 1].val_idx), "expr") == 0 &&
        self->tkns[i + 2].kind == TK_Colon;
}


// 2項演算子。`level`が大きいほど強く結びつく(順番はCと同じ)
static const struct {
    enum TknKind tkn;
    enum NodeKind node;
    int level;
} binary_ops[] = {
    {TK_OrOr, LogOr, 1},
    {TK_AndAnd, LogAnd, 2},
    {TK_EqEq, Eq, 3}, {TK_NotEq, Ne, 3},
    {TK_LAngleBracket, Lt, 4}, {TK_RAngleBracket, Gt, 4}, {TK_Le, Le, 4}, {TK_Ge, Ge, 4},
    {TK_Shl, Shl, 5}, {TK_Shr, Shr, 5},
    {TK_Plus, Add, 6}, {TK_Minus, Sub, 6},
    {TK_Asterisk, Mul, 7}, {TK_Slash, Div, 7}, {TK_Percent, Mod, 7},
};

// `level`以上の強さの2項演算子をまとめる。同じ強さは左から
static NodeIdx parse_binary(struct Parser* self, const int level) {
    NodeIdx left = parse_expr_unary(self);
    while (left != UINT32_MAX && self->idx < self->tkns_len) {
        const enum TknKind tkn = GET_TKN_KIND(self);
        size_t op = 0;
        const size_t ops_len = sizeof(binary_ops) / sizeof(binary_ops[0]);
        while (op < ops_len && binary_ops[op].tkn != tkn) {
            op++;
        }
        if (op == ops_len || binary_ops[op].level < level) {
            break;
        }
        advance_tkn(self);
        const NodeIdx right = parse_binary(self, binary_ops[op].level + 1);
        if (right == UINT32_MAX) {
            return UINT32_MAX;
        }
        const NodeIdx lhs = left;
        left = (NodeIdx)push_nodes(&self->nodes, binary_ops[op].node, left, right);
        self->nodes.span[left] = self->nodes.span[lhs];
        self->nodes.span[left].end = self->nodes.span[right].end;
    }
    return left;
}

NodeIdx parse_expr(struct Parser* self) {
    const NodeIdx expr = parse_binary(self, 1);
    // `x = i++` を、次の行の `++名前` と取り違えないようにする
    if (expr != UINT32_MAX && self->idx < self->tkns_len &&
        (GET_TKN_KIND(self) == TK_PlusPlus || GET_TKN_KIND(self) == TK_MinusMinus) &&
        !self->tkns[self->idx].newline_before) {
        LOG_ERR("`++`と`--`は文としてだけ書けます(式の中では使えません)");
        exit(1);
    }
    return expr;
}

// `!x`
static NodeIdx parse_expr_unary(struct Parser* self) {
    if (self->idx < self->tkns_len && GET_TKN_KIND(self) == TK_Not) {
        advance_tkn(self);
        const NodeIdx operand = parse_expr_unary(self);
        if (operand == UINT32_MAX) {
            return UINT32_MAX;
        }
        return (NodeIdx)push_nodes(&self->nodes, Not, operand, UINT32_MAX);
    }
    return parse_expr_val(self);
}

// current_tknの`<`が型引数の始まりなら1。`<名前, ..>` の後ろに `(` か `{` が続く形
// それ以外の`<`は比較
static int is_generic_ahead(const struct Parser* self) {
    size_t i = self->idx + 1;
    while (i + 1 < self->tkns_len && self->tkns[i].kind == TK_Ident) {
        if (self->tkns[i + 1].kind == TK_Comma) {
            i += 2;
            continue;
        }
        return self->tkns[i + 1].kind == TK_RAngleBracket && i + 2 < self->tkns_len &&
            (self->tkns[i + 2].kind == TK_LParen || self->tkns[i + 2].kind == TK_LBrace);
    }
    return 0;
}

static NodeIdx parse_expr_val(struct Parser* self) {
    const struct Tkn* token = current_tkn(self);
    if (token == NULL) {
        LOG_ERR("式がありません");
        return UINT32_MAX;
    }

    switch (token->kind) {
        case TK_Ident: {
            int val_idx = token->val_idx;
            next_tkn(self);
            if (val_idx < 0) {
                LOG_ERR("識別子の値がありません");
                return UINT32_MAX;
            }
            // `Self::func()` `Self<int> {}`
            val_idx = (int)resolve_self_name(self, (NodeIdx)val_idx);
            // 連結のメンバーを展開中なら、引数は呼び出し元の式に置き換える
            const NodeIdx arg = chain_arg((NodeIdx)val_idx);
            if (arg != UINT32_MAX) {
                return arg;
            }
            // `Data<int> { field: value }` か `func<int>(args)`
            if (self->idx < self->tkns_len && GET_TKN_KIND(self) == TK_LAngleBracket &&
                is_generic_ahead(self)) {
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
            const NodeIdx ptr = parse_expr(self);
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
            NodeIdx expr = parse_expr(self);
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
        const NodeIdx arg = parse_expr(self);
        if (arg == UINT32_MAX || push_scopes(&args, arg) < 0) {
            exit(1);
        }
    }
    const int args_node = push_scope_node(self, &args);
    del_scopes(&args);
    const NodeIdx call = (NodeIdx)push_nodes(&self->nodes, CallExpr, callee, (NodeIdx)args_node);
    const uint32_t end = self->nodes.span[call].end;
    self->nodes.span[call] = self->nodes.span[callee];
    self->nodes.span[call].end = end;

    // `a.b().c()` メソッドチェーン。続きの呼び出しは、手前の戻り値を`self`にする
    if (self->idx >= self->tkns_len || GET_TKN_KIND(self) != TK_Dot) {
        return call;
    }
    advance_tkn(self);
    token = current_tkn(self);
    TryNull(token);
    const struct Tkn* paren = peek_tkn(self);
    if (token->kind != TK_Ident || paren == NULL || paren->kind != TK_LParen) {
        LOG_ERR("呼び出しの後ろの`.`に書けるのはメソッドの呼び出しだけです");
        exit(1);
    }
    const NodeIdx next = (NodeIdx)push_nodes(&self->nodes, ChainGet, call, (NodeIdx)token->val_idx);
    const uint32_t name_end = self->nodes.span[next].end;
    self->nodes.span[next] = self->nodes.span[call];
    self->nodes.span[next].end = name_end;
    advance_tkn(self);
    return parse_call_args(self, next);
}
