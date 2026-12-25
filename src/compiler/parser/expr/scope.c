#include "parse.h"
#include "expr.h"


// `name:` の後ろを1項目分読む
// `stmts`   : 展開先の文のリスト。NULLならトップレベル
// `members` : 型のメンバーの集め先。NULLなら関数本体の直下(メンバーは書けない)
static void parse_item(struct Parser* self, struct Scopes* stmts, struct Scopes* members) {
    const struct Tkn* token = current_tkn(self);
    TryNullExit(token);
    if (token->kind != TK_Ident) {
        LOG_ERR("対応していないトークン %s", TK_NAME[token->kind]);
        exit(1);
    }
    const NodeIdx name_idx = token->val_idx;

    token = next_tkn(self);
    TryNullExit(token);
    if (token->kind != TK_Colon) {
        LOG_ERR("`:`がありません %s", TK_NAME[token->kind]);
        exit(1);
    }
    token = next_tkn(self);
    TryNullExit(token);

    // `name: {` はスコープ型
    if (token->kind == TK_LBrace) {
        const int def_idx = parse_scope_ty(self, name_idx, stmts);
        // メンバーを持つ型は、外側から見ても `name: 型` のメンバー
        if (def_idx >= 0 && members != NULL) {
            push_scopes(members, (NodeIdx)def_idx);
        }
        return;
    }

    // トップレベルの引数だけ書いた関数
    if (stmts == NULL && token->kind == TK_LParen) {
        make_param_node(self, name_idx, (NodeIdx)push_nodes(&self->nodes, NullTy, 0, 0));
        return;
    }

    const NodeIdx ty_idx = parse_ty_node(self);
    token = current_tkn(self);
    TryNullExit(token);

    if (token->kind == TK_Equal) {
        if (stmts == NULL) {
            LOG_ERR("トップレベルのスコープ型には値の定義を書けません: %s", str_table_get(name_idx));
            exit(1);
        }
        advance_tkn(self);
        const NodeIdx val_idx = parse_expr_add(self);
        if (val_idx == UINT32_MAX) {
            exit(1);
        }
        const int def_idx = push_nodes(&self->nodes, DefVar, name_idx, ty_idx);
        // 変数の型と名前のセットと、値のidxがセットになったノード
        const int result = push_nodes(&self->nodes, DefAllVar, def_idx, val_idx);
        if (push_scopes(stmts, (NodeIdx)result) < 0) {
            exit(1);
        }
        return;
    }

    // トップレベルの戻り値の型がある関数
    if (stmts == NULL && (token->kind == TK_LParen || token->kind == TK_LBrace)) {
        make_param_node(self, name_idx, ty_idx);
        return;
    }

    if (members == NULL) {
        LOG_ERR("`=`がありません: %s", str_table_get(name_idx));
        exit(1);
    }
    if (self->nodes.kind[ty_idx] == RetTy) {
        LOG_ERR("`ret`型はメンバーに使えません");
        exit(1);
    }
    const int member_idx = push_nodes(&self->nodes, DefVar, name_idx, ty_idx);
    if (push_scopes(members, (NodeIdx)member_idx) < 0) {
        exit(1);
    }
}

// `members`の中身を`self->scopes`に連続して置き、その範囲のScopeNodeを作る
static int push_scope_node(struct Parser* self, const struct Scopes* list) {
    const int start = self->scopes.len;
    for (int i = 0; i < list->len; i++) {
        if (push_scopes(&self->scopes, list->idxs[i]) < 0) {
            exit(1);
        }
    }
    return push_nodes(&self->nodes, ScopeNode, (NodeIdx)start, (NodeIdx)list->len);
}

// `{`から`}`までのスコープ型を読む
// メンバー(`name: 型`)があれば`name`を型として定義し、DefVar(name, ScopeNode)のidxを返す
// なければ中身はその場(`stmts`、NULLならトップレベル)にinline展開して -1 を返す
int parse_scope_ty(struct Parser* self, const NodeIdx name_idx, struct Scopes* stmts) {
    advance_tkn(self);

    struct Scopes members;
    if (init_scopes(&members) == -1) {
        exit(1);
    }
    const int stmts_len = stmts != NULL ? stmts->len : 0;
    const uint32_t funcs_len = self->func_nodes.node_len;

    for (;;) {
        const struct Tkn* token = current_tkn(self);
        TryNullExit(token);
        if (token->kind == TK_RBrace) {
            advance_tkn(self);
            break;
        }
        parse_item(self, stmts, &members);
    }

    int def_idx = -1;
    if (members.len > 0) {
        if ((stmts != NULL && stmts->len != stmts_len) ||
            self->func_nodes.node_len != funcs_len) {
            LOG_ERR("型のメンバーと、展開する定義は混在できません: %s", str_table_get(name_idx));
            exit(1);
        }
        const int scope_node = push_scope_node(self, &members);
        def_idx = push_nodes(&self->nodes, DefVar, name_idx, (NodeIdx)scope_node);
    }
    del_scopes(&members);
    return def_idx;
}

// 関数の本体
int parse_scope_expr(struct Parser* self) {
    const struct Tkn* token = current_tkn(self);
    if (token == NULL || token->kind != TK_LBrace) {
        LOG_ERR("{がない");
        return PE_NotFoundLBraceScopeStart;
    }
    advance_tkn(self);

    // 中で型を定義しても文の範囲が連続するように、一旦ここに集める
    struct Scopes stmts;
    if (init_scopes(&stmts) == -1) {
        exit(1);
    }

    for (;;) {
        token = current_tkn(self);
        TryNullExit(token);
        if (token->kind == TK_RBrace) {
            advance_tkn(self);
            break;
        }
        parse_item(self, &stmts, NULL);
    }

    const int scope_node = push_scope_node(self, &stmts);
    del_scopes(&stmts);
    return scope_node;
}
