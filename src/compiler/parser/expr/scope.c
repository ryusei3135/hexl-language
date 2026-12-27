#include "parse.h"
#include "expr.h"


// `(expr:expr)*` の差し込み位置は、文のリストの中の NullParam で表す
static void parse_call(struct Parser* self, const NodeIdx name_idx, struct Scopes* stmts);

static void expect_tkn(struct Parser* self, const enum TknKind kind) {
    const struct Tkn* token = current_tkn(self);
    TryNullExit(token);
    if (token->kind != kind) {
        LOG_ERR("%s がありません -> %s", TK_NAME[kind], TK_NAME[token->kind]);
        exit(1);
    }
    advance_tkn(self);
}

static void append(struct Scopes* list, const NodeIdx node) {
    if (push_scopes(list, node) < 0) {
        exit(1);
    }
}

static int has_hole(const struct Parser* self, const struct Scopes* list) {
    for (int i = 0; i < list->len; i++) {
        if (self->nodes.kind[list->idxs[i]] == NullParam) {
            return 1;
        }
    }
    return 0;
}

static void expect_expr_word(struct Parser* self) {
    const struct Tkn* token = current_tkn(self);
    TryNullExit(token);
    if (token->kind != TK_Ident || strcmp(str_table_get(token->val_idx), "expr") != 0) {
        LOG_ERR("差し込み位置は `(expr:expr)*` と書きます");
        exit(1);
    }
    advance_tkn(self);
}

// `(expr:expr)*`
static void parse_hole(struct Parser* self, struct Scopes* stmts) {
    expect_tkn(self, TK_LParen);
    expect_expr_word(self);
    expect_tkn(self, TK_Colon);
    expect_expr_word(self);
    expect_tkn(self, TK_RParen);
    expect_tkn(self, TK_Asterisk);
    append(stmts, (NodeIdx)push_nodes(&self->nodes, NullParam, 0, 0));
}

// `{ field: value ... }` (current_tknは`{`)
// `ty_idx`は`Data<int>{}`の型。`ret {}`は関数の戻り値の型から決まるので UINT32_MAX
NodeIdx parse_struct_lit(struct Parser* self, const NodeIdx ty_idx) {
    expect_tkn(self, TK_LBrace);
    struct Scopes fields;
    if (init_scopes(&fields) == -1) {
        exit(1);
    }
    for (;;) {
        const struct Tkn* token = current_tkn(self);
        TryNull(token);
        if (token->kind == TK_RBrace) {
            advance_tkn(self);
            break;
        }
        if (token->kind != TK_Ident) {
            LOG_ERR("フィールド名が必要です %s", TK_NAME[token->kind]);
            exit(1);
        }
        const NodeIdx field = token->val_idx;
        advance_tkn(self);
        expect_tkn(self, TK_Colon);
        const NodeIdx value = parse_expr_add(self);
        if (value == UINT32_MAX) {
            exit(1);
        }
        append(&fields, (NodeIdx)push_nodes(&self->nodes, FieldInit, field, value));
    }
    const int list = push_scope_node(self, &fields);
    del_scopes(&fields);
    return (NodeIdx)push_nodes(&self->nodes, StructLit, (NodeIdx)list, ty_idx);
}

static void append_def(struct Parser* self, struct Scopes* stmts,
    const NodeIdx name_idx, const NodeIdx ty_idx, const NodeIdx val_idx) {
    if (val_idx == UINT32_MAX) {
        exit(1);
    }
    const int def_idx = push_nodes(&self->nodes, DefVar, name_idx, ty_idx);
    // 変数の型と名前のセットと、値のidxがセットになったノード
    append(stmts, (NodeIdx)push_nodes(&self->nodes, DefAllVar, def_idx, val_idx));
}

// `{}`の中の1項目を読んで`stmts`に追加する
// `top`が真ならトップレベルの`{}`の中で、関数も定義できる
static void parse_item(struct Parser* self, struct Scopes* stmts, const int top) {
    const struct Tkn* token = current_tkn(self);
    TryNullExit(token);
    if (token->kind == TK_LParen) {
        parse_hole(self, stmts);
        return;
    }
    if (token->kind != TK_Ident) {
        LOG_ERR("対応していないトークン %s", TK_NAME[token->kind]);
        exit(1);
    }
    const NodeIdx name_idx = token->val_idx;

    token = next_tkn(self);
    TryNullExit(token);
    // `func<int>()` 戻り値を使わない呼び出し
    if (!top && token->kind == TK_LAngleBracket) {
        append(stmts, parse_generic_call(self, name_idx));
        return;
    }
    // `name(...) {...}` は型の呼び出し
    if (token->kind == TK_LParen) {
        parse_call(self, name_idx, stmts);
        return;
    }
    // `Struct::func()` 戻り値を使わない呼び出し
    if (!top && token->kind == TK_ColonColon) {
        advance_tkn(self);
        append(stmts, parse_member(self, name_idx, PathGet));
        return;
    }
    expect_tkn(self, TK_Colon);
    token = current_tkn(self);
    TryNullExit(token);

    // `name: <T>...` はジェネリックの定義
    if (top && token->kind == TK_LAngleBracket) {
        parse_generic_def(self, name_idx);
        return;
    }

    // `name: {` はスコープ型
    if (token->kind == TK_LBrace) {
        parse_scope_ty(self, name_idx, stmts, top);
        return;
    }

    const struct Tkn* after = peek_tkn(self);
    // `name: Struct::func()` 型は戻り値の型から推論する
    if (token->kind == TK_Ident && after != NULL && after->kind == TK_ColonColon) {
        const NodeIdx call = parse_expr_add(self);
        if (call == UINT32_MAX || self->nodes.kind[call] != CallExpr) {
            LOG_ERR("型を省略できるのは`Struct::func()`だけで初期化するときです: %s",
                str_table_get(name_idx));
            exit(1);
        }
        append_def(self, stmts, name_idx, (NodeIdx)push_nodes(&self->nodes, InferTy, 0, 0), call);
        return;
    }

    // `obj:method()` 戻り値を使わない呼び出し
    if (!top && token->kind == TK_Ident && after != NULL && after->kind == TK_LParen) {
        append(stmts, parse_member(self, name_idx, FieldGet));
        return;
    }

    // トップレベルの引数だけ書いた関数
    if (top && token->kind == TK_LParen) {
        make_param_node(self, name_idx, (NodeIdx)push_nodes(&self->nodes, NullTy, 0, 0));
        return;
    }

    const NodeIdx ty_idx = parse_ty_node(self);
    token = current_tkn(self);
    TryNullExit(token);

    // トップレベルの戻り値の型がある関数
    if (top && (token->kind == TK_LParen || token->kind == TK_LBrace)) {
        make_param_node(self, name_idx, ty_idx);
        return;
    }

    // `name: 型 = 値` の`=`は省略できる。`{}`は構造体の値
    NodeIdx val_idx;
    if (!top && token->kind == TK_LBrace) {
        val_idx = parse_struct_lit(self, UINT32_MAX);
    } else {
        if (token->kind == TK_Equal) {
            advance_tkn(self);
        }
        val_idx = parse_expr_add(self);
    }
    append_def(self, stmts, name_idx, ty_idx, val_idx);
}

// `{`から`}`までを読んで`stmts`に集める
static void parse_block(struct Parser* self, struct Scopes* stmts, const int top) {
    expect_tkn(self, TK_LBrace);
    for (;;) {
        const struct Tkn* token = current_tkn(self);
        TryNullExit(token);
        if (token->kind == TK_RBrace) {
            advance_tkn(self);
            return;
        }
        parse_item(self, stmts, top);
    }
}

// `list`の中身を`self->scopes`に連続して置き、その範囲のScopeNodeを作る
int push_scope_node(struct Parser* self, const struct Scopes* list) {
    const int start = self->scopes.len;
    for (int i = 0; i < list->len; i++) {
        if (push_scopes(&self->scopes, list->idxs[i]) < 0) {
            exit(1);
        }
    }
    return push_nodes(&self->nodes, ScopeNode, (NodeIdx)start, (NodeIdx)list->len);
}

// 引数を持つ型は DefAllVar(DefVar(name, ScopeNode), 引数) として記録されている
// 後から定義したものを優先し、なければ -1
static int find_param_ty(const struct Parser* self, const char* name) {
    const struct Nodes* n = &self->nodes;
    for (int i = n->node_len - 1; i >= 0; i--) {
        if (n->kind[i] != DefAllVar) {
            continue;
        }
        const NodeIdx def = n->left[i];
        if (n->kind[n->right[def]] == ScopeNode &&
            strcmp(str_table_get(n->left[def]), name) == 0) {
            return i;
        }
    }
    return -1;
}

// 引数の木を左から順に`out`へ並べる
static void collect_params(const struct Nodes* n, const NodeIdx idx, struct Scopes* out) {
    if (n->kind[idx] == ParamBranch) {
        collect_params(n, n->left[idx], out);
        collect_params(n, n->right[idx], out);
    } else if (n->kind[idx] == Param) {
        if (push_scopes(out, idx) < 0) {
            exit(1);
        }
    }
}

// `(expr:expr)*`を持つ本体を型として記録する
static void define_ty(struct Parser* self, const NodeIdx name_idx, const struct Scopes* body, const NodeIdx param_idx) {
    const int scope_node = push_scope_node(self, body);
    const int def_idx = push_nodes(&self->nodes, DefVar, name_idx, (NodeIdx)scope_node);
    push_nodes(&self->nodes, DefAllVar, def_idx, param_idx);
}

// `name: {...}`
// `(expr:expr)*`があれば`name`を型として定義する
// なければ中身はその場にinline展開する。`parent`がNULLならトップレベルの直下
void parse_scope_ty(struct Parser* self, const NodeIdx name_idx, struct Scopes* parent, const int top) {
    struct Scopes body;
    if (init_scopes(&body) == -1) {
        exit(1);
    }
    const uint32_t funcs_len = self->func_nodes.node_len;
    parse_block(self, &body, top);

    if (has_hole(self, &body)) {
        if (self->func_nodes.node_len != funcs_len) {
            LOG_ERR("`(expr:expr)*`を持つ型の中には関数を書けません: %s", str_table_get(name_idx));
            exit(1);
        }
        define_ty(self, name_idx, &body, (NodeIdx)push_nodes(&self->nodes, NullParam, 0, 0));
    } else if (parent != NULL) {
        for (int i = 0; i < body.len; i++) {
            append(parent, body.idxs[i]);
        }
    } else if (body.len > 0) {
        LOG_ERR("トップレベルには値の定義を展開できません: %s", str_table_get(name_idx));
        exit(1);
    }
    del_scopes(&body);
}

// `name(args) {block}` (current_tknは`(`)
// 型の本体の`(expr:expr)*`をblockに置き換えて、
// 文として ParamBranch(引数の定義のScopeNode, 展開後のScopeNode) を追加する
static void parse_call(struct Parser* self, const NodeIdx name_idx, struct Scopes* stmts) {
    const char* name = str_table_get(name_idx);
    const int ty = find_param_ty(self, name);
    if (ty < 0) {
        LOG_ERR("呼び出せる型がありません(呼び出しより前に定義してください): %s", name);
        exit(1);
    }
    const NodeIdx body = self->nodes.right[self->nodes.left[ty]];

    struct Scopes params, args, block, expanded;
    if (init_scopes(&params) == -1 || init_scopes(&args) == -1 ||
        init_scopes(&block) == -1 || init_scopes(&expanded) == -1) {
        exit(1);
    }
    collect_params(&self->nodes, self->nodes.right[ty], &params);

    expect_tkn(self, TK_LParen);
    for (int i = 0; i < params.len; i++) {
        if (i > 0) {
            expect_tkn(self, TK_Comma);
        }
        const NodeIdx val_idx = parse_expr_add(self);
        if (val_idx == UINT32_MAX) {
            exit(1);
        }
        const NodeIdx param = params.idxs[i];
        const int def_idx = push_nodes(
            &self->nodes, DefVar, self->nodes.left[param], self->nodes.right[param]);
        append(&args, (NodeIdx)push_nodes(&self->nodes, DefAllVar, def_idx, val_idx));
    }
    // 引数が多い場合はここでエラーになる
    expect_tkn(self, TK_RParen);

    parse_block(self, &block, 0);
    if (has_hole(self, &block)) {
        LOG_ERR("呼び出しの`{}`には`(expr:expr)*`を書けません: %s", name);
        exit(1);
    }

    for (NodeIdx i = 0; i < self->nodes.right[body]; i++) {
        const NodeIdx stmt = self->scopes.idxs[self->nodes.left[body] + i];
        if (self->nodes.kind[stmt] != NullParam) {
            append(&expanded, stmt);
            continue;
        }
        for (int j = 0; j < block.len; j++) {
            append(&expanded, block.idxs[j]);
        }
    }

    const int args_node = push_scope_node(self, &args);
    const int expanded_node = push_scope_node(self, &expanded);
    append(stmts, (NodeIdx)push_nodes(&self->nodes, ParamBranch, args_node, expanded_node));
    del_scopes(&params);
    del_scopes(&args);
    del_scopes(&block);
    del_scopes(&expanded);
}

// `name: (params) {...}` の本体
// `(expr:expr)*`があれば`name`を引数を持つ型として定義して -1、なければ関数本体のScopeNodeを返す
int parse_param_body(struct Parser* self, const NodeIdx name_idx, const NodeIdx param_idx) {
    struct Scopes stmts;
    if (init_scopes(&stmts) == -1) {
        exit(1);
    }
    parse_block(self, &stmts, 0);

    int body = -1;
    if (has_hole(self, &stmts)) {
        // 引数の型は型名だけ
        struct Scopes params;
        if (init_scopes(&params) == -1) {
            exit(1);
        }
        collect_params(&self->nodes, param_idx, &params);
        for (int i = 0; i < params.len; i++) {
            if (self->nodes.kind[self->nodes.right[params.idxs[i]]] != TyName) {
                LOG_ERR("型の引数には型名だけが使えます: %s", str_table_get(name_idx));
                exit(1);
            }
        }
        del_scopes(&params);
        define_ty(self, name_idx, &stmts, param_idx);
    } else {
        body = push_scope_node(self, &stmts);
    }
    del_scopes(&stmts);
    return body;
}

// 戻り値の型がある関数の本体
int parse_scope_expr(struct Parser* self) {
    const struct Tkn* token = current_tkn(self);
    if (token == NULL || token->kind != TK_LBrace) {
        LOG_ERR("{がない");
        return PE_NotFoundLBraceScopeStart;
    }

    // 中で型を定義しても文の範囲が連続するように、一旦ここに集める
    struct Scopes stmts;
    if (init_scopes(&stmts) == -1) {
        exit(1);
    }
    parse_block(self, &stmts, 0);
    if (has_hole(self, &stmts)) {
        LOG_ERR("戻り値の型がある関数には`(expr:expr)*`を書けません");
        exit(1);
    }

    const int scope_node = push_scope_node(self, &stmts);
    del_scopes(&stmts);
    return scope_node;
}
