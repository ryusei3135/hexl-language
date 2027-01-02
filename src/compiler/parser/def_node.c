/*
*  構造体や関数のなどの定義する構文のトークンをノードへ
*  変換する関数
*/

#include "parse.h"
#include "tkn.h"
#include "expr/expr.h"
#include "node/node_mem.h"


static NodeIdx make_null_param_node(struct Parser* self) {
    return push_nodes(&self->nodes, NullParam, 0, 0);
}

static int is_word_colon(const struct Parser* self, const char* word);

// 一番左の`inline:`を1つだけ外した型
static NodeIdx skip_head_inline(const struct Parser* self, const NodeIdx ty) {
    if (self->nodes.kind[ty] == ModifierTy && self->nodes.right[ty] != UINT32_MAX &&
        strcmp(str_table_get(self->nodes.right[ty]), "inline") == 0) {
        return self->nodes.left[ty];
    }
    return ty;
}

// 関数の`inline:`は`name:`のすぐ後ろか`pub:`の次にだけ書ける
// `ty`の中(型の前の修飾)に`inline:`があればエラー
static void reject_inner_inline(const struct Parser* self, NodeIdx ty, const NodeIdx name_idx) {
    for (; self->nodes.kind[ty] == ModifierTy; ty = self->nodes.left[ty]) {
        if (self->nodes.right[ty] != UINT32_MAX &&
            strcmp(str_table_get(self->nodes.right[ty]), "inline") == 0) {
            LOG_ERR("`inline`は`pub`の次に書きます (`name:pub:inline:<T>T(..)`): %s",
                str_table_get(name_idx));
            exit(1);
        }
    }
}

// この関数を呼ぶときは必ずidentから始まることが前提
// 関数の引数の定義を処理する関数
// 関数が終わるときは、呼び出し元で`{`がcurrent_tknで取得できる
// 呼び出し元では、current_tknを使うことを想定
static NodeIdx parse_func_param_syntax(struct Parser* self) {
    int param_name_idx = -1;
    int last = 0;
    int left = 0;

    for(;;) {
        const struct Tkn* t = current_tkn(self);
        TryNull(t);
        switch (t->kind) {
            case TK_Ident:
                // 引数の名前のidxはからである必要がある
                if (param_name_idx != -1) {
                    LOG_ERR("Identの次にIdentは 引数では来ません");
                    exit(1);
                } else {
                    param_name_idx = t->val_idx;
                    advance_tkn(self);
                }
                break;
            case TK_Colon:
                // 引数の定義の名前のidxがすでになければいけない
                if (param_name_idx == -1) {
                    LOG_ERR("引数の名前がありません");
                    exit(1);
                } else {
                    // `parse_ty_node`はIdentから始まるため、一つ進める
                    advance_tkn(self);
                    const NodeIdx ty_idx = parse_value_ty_node(self);
                    left = push_nodes(&self->nodes, Param, param_name_idx, ty_idx);
                    param_name_idx = -1;
                }
                break;
            case TK_Comma:
                // leftは正しい構文の場合、必ず0にはならない、`TK_Colon`ではすでに、1以上になっている
                if (left == 0) {
                    LOG_ERR(",が無効な位置にあります");
                    exit(1);
                }
                if (last == 0) {
                    last = left;
                } else {
                    last = push_nodes(&self->nodes, ParamBranch, last, left);
                }
                left = 0;
                advance_tkn(self);
                break;
            case TK_RParen:
                advance_tkn(self);
                // 引数が一つもないならnull引数を作成し、終了
                if (param_name_idx == -1 && last == 0) {
                    if (left == 0) {
                        return make_null_param_node(self);
                    }
                    return left;
                }
                // 引数がある場合の処理
                if (param_name_idx == -1 && last != 0) {
                    if (left == 0) {
                        return last;
                    }
                    return push_nodes(&self->nodes, ParamBranch, last, left);
                } else {
                    LOG_ERR("Jj");
                    exit(1);
                }
            default:
                LOG_ERR("式として使えないトークンです %s", TK_NAME[t->kind]);
                exit(1);
        }
    }
}

// 引数の後ろの `: A: B` を読み、`ty`を ModifierTy で包んで返す
// `: {` の `:` はここでは読まない
static NodeIdx parse_modifiers(struct Parser* self, NodeIdx ty) {
    for (;;) {
        const struct Tkn* t = current_tkn(self);
        if (t == NULL || t->kind != TK_Colon) {
            return ty;
        }
        const struct Tkn* name = peek_tkn(self);
        TryNull(name);
        if (name->kind == TK_LBrace) {
            return ty;
        }
        if (name->kind != TK_Ident) {
            LOG_ERR("`:`の後には修飾の名前が必要です %s", TK_NAME[name->kind]);
            exit(1);
        }
        const NodeIdx name_idx = name->val_idx;
        if (strcmp(str_table_get(name_idx), "pub") == 0 ||
            strcmp(str_table_get(name_idx), "inline") == 0) {
            LOG_ERR("`%s`は後ろに書けません (`name:pub:inline:<T>T(..)`)", str_table_get(name_idx));
            exit(1);
        }
        advance_tkn(self);
        advance_tkn(self);
        ty = (NodeIdx)push_nodes(&self->nodes, ModifierTy, ty, name_idx);
    }
}

// `{(expr:expr)*}` の後ろに本体の`{`か次の修飾が続くかどうか
static int is_block_modifier(const struct Parser* self) {
    static const enum TknKind pattern[] = {
        TK_LBrace, TK_LParen, TK_Ident, TK_Colon,
        TK_Ident, TK_RParen, TK_Asterisk, TK_RBrace,
    };
    const size_t len = sizeof(pattern) / sizeof(pattern[0]);
    const int has_colon = self->tkns[self->idx].kind == TK_Colon;
    const size_t start = self->idx + (has_colon ? 1 : 0);
    if (self->tkns[self->idx].kind != TK_LBrace && !has_colon) {
        return 0;
    }
    for (size_t i = 0; i < len; i++) {
        if (start + i >= self->tkns_len) {
            return 0;
        }
        const struct Tkn* t = &self->tkns[start + i];
        if (t->kind != pattern[i] ||
            (t->kind == TK_Ident && strcmp(str_table_get(t->val_idx), "expr") != 0)) {
            return 0;
        }
    }
    if (start + len >= self->tkns_len) {
        return 0;
    }
    const enum TknKind next = self->tkns[start + len].kind;
    return next == TK_LBrace || next == TK_Colon;
}

// 関数の名前のidxと引数のノードがあるidxをもらい関数のノードを作成する
static inline void assemble_func_node(
    struct Parser* self, 
    const NodeIdx def_name_idx, 
    const NodeIdx param_idx,
    const NodeIdx ret_ty_idx
) {
    int body;
    reject_inner_inline(self, skip_head_inline(self, ret_ty_idx), def_name_idx);
    NodeIdx full_ty_idx = parse_modifiers(self, ret_ty_idx);
    if (current_tkn(self) != NULL && is_block_modifier(self)) {
        if (self->nodes.kind[ret_ty_idx] != NullTy) {
            LOG_ERR("`{(expr:expr)*}`の修飾は戻り値のない定義にだけ付けられます: %s",
                str_table_get(def_name_idx));
            exit(1);
        }
        self->idx += GET_TKN_KIND(self) == TK_Colon ? 9 : 8;
        full_ty_idx = (NodeIdx)push_nodes(&self->nodes, ModifierTy, full_ty_idx, UINT32_MAX);
        full_ty_idx = parse_modifiers(self, full_ty_idx);
        define_block_ty(self, def_name_idx, param_idx, full_ty_idx);
        return;
    }
    // 戻り値の型がない `name: (params) {}` は、型の定義にもなる
    if (self->nodes.kind[ret_ty_idx] == NullTy) {
        // `(params): {}` とも書ける
        const struct Tkn* t = current_tkn(self);
        if (t != NULL && t->kind == TK_Colon) {
            advance_tkn(self);
        }
        body = parse_param_body(self, def_name_idx, param_idx);
        if (body < 0) {
            // 型の定義には戻り値がないので、修飾は付けられない
            if (full_ty_idx != ret_ty_idx) {
                LOG_ERR("型の定義には修飾を付けられません: %s", str_table_get(def_name_idx));
                exit(1);
            }
            return;
        }
    } else {
        body = parse_scope_expr(self, param_idx);
    }
    // 関数のノードを作成
    push_func_nodes(&self->func_nodes, def_name_idx, param_idx, body, full_ty_idx);
}

void make_param_node(struct Parser* self, const NodeIdx def_name_idx, const NodeIdx ret_ty_idx) {
    const struct Tkn* curr_tkn = current_tkn(self);

    if (curr_tkn->kind == TK_LParen) {
        advance_tkn(self);
        // 関数のノードを作成
        assemble_func_node(self, def_name_idx, parse_func_param_syntax(self), ret_ty_idx);
        return;
    }
    // 引数なしの関数のノードを作成する
    assemble_func_node(self, def_name_idx, make_null_param_node(self), ret_ty_idx);
}

static void expect_kind(struct Parser* self, const enum TknKind kind) {
    const struct Tkn* t = current_tkn(self);
    TryNull(t);
    if (t->kind != kind) {
        LOG_ERR("%s がありません -> %s", TK_NAME[kind], TK_NAME[t->kind]);
        exit(1);
    }
    advance_tkn(self);
}

// `ty`が今の構造体へのポインタ(`Self*`)なら指している型、違えば UINT32_MAX
static NodeIdx self_ptr_base(const struct Parser* self, const NodeIdx ty) {
    if (self->nodes.kind[ty] != Ptr || self->nodes.right[ty] != 1) {
        return UINT32_MAX;
    }
    const NodeIdx base = self->nodes.left[ty];
    const enum NodeKind kind = self->nodes.kind[base];
    if ((kind != TyName && kind != GenericTy) ||
        strcmp(str_table_get(self->nodes.left[base]), str_table_get(self->self_name)) != 0) {
        return UINT32_MAX;
    }
    return base;
}

// 戻り値の`Self*`は「`self`自身を返す」。型は構造体にして、目印の修飾で包む
// `inline:`などの修飾の中にあるポインタも置き換える
static NodeIdx lower_self_ret(struct Parser* self, const NodeIdx ty, const NodeIdx params,
    const NodeIdx name) {
    if (self->nodes.kind[ty] == ModifierTy) {
        const NodeIdx inner = lower_self_ret(self, self->nodes.left[ty], params, name);
        self->nodes.left[ty] = inner;
        return ty;
    }
    const NodeIdx base = self_ptr_base(self, ty);
    if (base == UINT32_MAX) {
        return ty;
    }
    NodeIdx first = params;
    while (self->nodes.kind[first] == ParamBranch) {
        first = self->nodes.left[first];
    }
    if (self->nodes.kind[first] != Param ||
        self->nodes.kind[self->nodes.right[first]] != NullTy) {
        LOG_ERR("`Self*`を返せるのは`self`を取るメソッドだけです: %s", str_table_get(name));
        exit(1);
    }
    const int mark = push_str_table("*self", 5);
    return (NodeIdx)push_nodes(&self->nodes, ModifierTy, base, (NodeIdx)mark);
}

// メソッドの引数。第1引数だけは型を省略でき、自分自身のポインタになる(型はNullTy)
static NodeIdx parse_method_params(struct Parser* self) {
    expect_kind(self, TK_LParen);
    int tree = -1;
    int count = 0;
    for (;;) {
        const struct Tkn* t = current_tkn(self);
        TryNull(t);
        if (t->kind == TK_RParen) {
            advance_tkn(self);
            break;
        }
        if (count > 0) {
            expect_kind(self, TK_Comma);
            t = current_tkn(self);
        }
        if (t->kind != TK_Ident) {
            LOG_ERR("引数の名前がありません %s", TK_NAME[t->kind]);
            exit(1);
        }
        const NodeIdx name = t->val_idx;
        advance_tkn(self);
        NodeIdx ty;
        if (current_tkn(self) != NULL && GET_TKN_KIND(self) == TK_Colon) {
            advance_tkn(self);
            ty = parse_value_ty_node(self);
        } else if (count == 0 && current_tkn(self) != NULL && GET_TKN_KIND(self) == TK_Ident) {
            // `self Self*` は `:` を省略できる
            ty = parse_value_ty_node(self);
        } else if (count == 0) {
            ty = (NodeIdx)push_nodes(&self->nodes, NullTy, 0, 0);
        } else {
            LOG_ERR("型を省略できるのは第1引数だけです: %s", str_table_get(name));
            exit(1);
        }
        // `self: Self*` は型を省略した`self`と同じ
        if (count == 0 && self_ptr_base(self, ty) != UINT32_MAX) {
            ty = (NodeIdx)push_nodes(&self->nodes, NullTy, 0, 0);
        } else if (count == 0 && strcmp(str_table_get(name), "self") == 0 &&
            self->nodes.kind[ty] != NullTy) {
            LOG_ERR("`self`の型は`Self*`だけです");
            exit(1);
        }
        const int param = push_nodes(&self->nodes, Param, name, ty);
        tree = tree < 0 ? param : push_nodes(&self->nodes, ParamBranch, (NodeIdx)tree, (NodeIdx)param);
        count++;
    }
    return tree < 0 ? make_null_param_node(self) : (NodeIdx)tree;
}

// `<T, U>` を読んでGenericノードを`out`に集める (current_tknは`<`)
static void parse_generic_params(struct Parser*restrict self, struct Scopes*restrict out) {
    expect_kind(self, TK_LAngleBracket);
    for (;;) {
        const struct Tkn* t = current_tkn(self);
        TryNull(t);
        if (t->kind != TK_Ident) {
            LOG_ERR("ジェネリックの名前が必要です %s", TK_NAME[t->kind]);
            exit(1);
        }
        const NodeIdx name = t->val_idx;
        const char* str = str_table_get(name);
        if (strcmp(str, "pub") == 0 || strcmp(str, "ret") == 0) {
            LOG_ERR("ジェネリックの名前に使えません: %s", str);
            exit(1);
        }
        for (int i = 0; i < out->len; i++) {
            if (strcmp(str_table_get(self->nodes.left[out->idxs[i]]), str) == 0) {
                LOG_ERR("ジェネリックが重複しています: %s", str);
                exit(1);
            }
        }
        const int node = push_nodes(&self->nodes, Generic, name, (NodeIdx)out->len);
        if (node < 0 || push_scopes(out, (NodeIdx)node) < 0) {
            LOG_ERR("ジェネリックの追加に失敗しました");
            exit(1);
        }
        advance_tkn(self);

        t = current_tkn(self);
        TryNull(t);
        if (t->kind == TK_RAngleBracket) {
            advance_tkn(self);
            return;
        }
        expect_kind(self, TK_Comma);
    }
}

// `name: struct { ... }` か `name: <T, ..>struct { ... }` (current_tknは`<`か`{`)
static void parse_struct(struct Parser* self, const NodeIdx struct_name) {
    if (strcmp(str_table_get(struct_name), "Self") == 0) {
        LOG_ERR("`Self`は構造体の名前に使えません");
        exit(1);
    }
    self->self_name = struct_name;
    const int struct_idx = make_new_struct(&self->struct_nodes, struct_name);

    if (struct_idx < 0) {
        exit(1);
    }

    struct Scopes generics;
    if (init_scopes(&generics) == -1) {
        exit(1);
    }
    TryNull(current_tkn(self));
    if (GET_TKN_KIND(self) == TK_LAngleBracket) {
        parse_generic_params(self, &generics);
        self->struct_nodes.generics[struct_idx] = (NodeIdx)push_scope_node(self, &generics);
        self->generics = &generics;
        const struct Tkn* t = current_tkn(self);
        TryNull(t);
        if (t->kind != TK_Ident || strcmp(str_table_get(t->val_idx), "struct") != 0) {
            LOG_ERR("`<..>`の後には`struct`が必要です");
            exit(1);
        }
        advance_tkn(self);
    }

    expect_kind(self, TK_LBrace);
    for (;;) {
        const struct Tkn* t = current_tkn(self);
        TryNull(t);
        if (t->kind == TK_RBrace) {
            advance_tkn(self);
            break;
        }
        if (t->kind != TK_Ident) {
            LOG_ERR("structの中で使えないトークンです %s", TK_NAME[t->kind]);
            exit(1);
        }
        const NodeIdx name = t->val_idx;
        advance_tkn(self);
        expect_kind(self, TK_Colon);

        // 連結して呼ぶメンバーと`end: {}`
        if (parse_chain_member(self, struct_name, name)) {
            continue;
        }

        // `name:pub:型(self) {..}`
        TryNull(current_tkn(self));
        const int is_pub = is_word_colon(self, "pub");
        if (is_pub) {
            advance_tkn(self);
            advance_tkn(self);
        }

        NodeIdx ty;
        TryNull(current_tkn(self));
        if (GET_TKN_KIND(self) == TK_LParen) {
            ty = (NodeIdx)push_nodes(&self->nodes, NullTy, 0, 0);
        } else {
            ty = parse_value_ty_node(self);
        }
        TryNull(current_tkn(self));
        if (GET_TKN_KIND(self) != TK_LParen && GET_TKN_KIND(self) != TK_LBrace) {
            if (is_pub) {
                LOG_ERR("フィールドに`pub`は付けられません: %s", str_table_get(name));
                exit(1);
            }
            add_struct_field(self, struct_idx, name, ty);
            continue;
        }

        // メソッドは `struct名.メソッド名` という関数になる
        char mangled[256];
        const int len = snprintf(mangled, sizeof(mangled), "%s.%s",
            str_table_get(struct_name), str_table_get(name));
        if (len < 0 || len >= (int)sizeof(mangled)) {
            LOG_ERR("名前が長すぎます");
            exit(1);
        }
        const int func_name = push_str_table(mangled, (uint32_t)len);
        const NodeIdx params = GET_TKN_KIND(self) == TK_LParen
            ? parse_method_params(self) : make_null_param_node(self);
        reject_inner_inline(self, skip_head_inline(self, ty), name);
        ty = lower_self_ret(self, ty, params, name);
        ty = parse_modifiers(self, ty);
        if (is_pub) {
            ty = (NodeIdx)push_nodes(&self->nodes, PubTy, ty, UINT32_MAX);
        }
        const int body = parse_scope_expr(self, params);
        push_func_nodes(&self->func_nodes, (NodeIdx)func_name, params, (NodeIdx)body, ty);
    }
    
    make_struct_padding(self, struct_idx);
    self->generics = NULL;
    self->self_name = UINT32_MAX;
    del_scopes(&generics);
}

// `<..>`の後ろが `struct {` かどうか (current_tknは`<`)
static int is_generic_struct(const struct Parser* self) {
    for (size_t i = self->idx + 1; i + 2 < self->tkns_len; i++) {
        if (self->tkns[i].kind == TK_RAngleBracket) {
            return self->tkns[i + 1].kind == TK_Ident &&
                strcmp(str_table_get(self->tkns[i + 1].val_idx), "struct") == 0 &&
                self->tkns[i + 2].kind == TK_LBrace;
        }
    }
    return 0;
}

void parse_generic_def(struct Parser* self, const NodeIdx name_idx) {
    if (is_generic_struct(self)) {
        parse_struct(self, name_idx);
        return;
    }

    struct Scopes generics;
    if (init_scopes(&generics) == -1) {
        exit(1);
    }
    parse_generic_params(self, &generics);
    self->generics = &generics;

    // 戻り値の型は省略できる
    TryNull(current_tkn(self));
    const NodeIdx ret_ty = GET_TKN_KIND(self) == TK_LParen
        ? (NodeIdx)push_nodes(&self->nodes, NullTy, 0, 0)
        : parse_value_ty_node(self);
    reject_inner_inline(self, ret_ty, name_idx);

    TryNull(current_tkn(self));
    NodeIdx params;
    if (GET_TKN_KIND(self) == TK_LParen) {
        advance_tkn(self);
        params = parse_func_param_syntax(self);
    } else {
        params = make_null_param_node(self);
    }
    const NodeIdx full_ret_ty = parse_modifiers(self, ret_ty);
    // `(params): {}` とも書ける
    if (current_tkn(self) != NULL && GET_TKN_KIND(self) == TK_Colon) {
        advance_tkn(self);
    }
    const int body = parse_scope_expr(self, params);
    if (body < 0) {
        exit(1);
    }
    self->generics = NULL;

    const int list = push_scope_node(self, &generics);
    del_scopes(&generics);
    if (push_func_nodes(&self->func_nodes, name_idx, params, (NodeIdx)body, full_ret_ty) == ErrMemAllocFailed) {
        LOG_ERR("関数の追加に失敗しました");
        exit(1);
    }
    self->func_nodes.generics[self->func_nodes.node_len - 1] = (NodeIdx)list;
}

// current_tknが`word:`なら1
static int is_word_colon(const struct Parser* self, const char* word) {
    const struct Tkn* t = current_tkn(self);
    const struct Tkn* next = peek_tkn(self);
    return t != NULL && next != NULL && t->kind == TK_Ident && next->kind == TK_Colon &&
        strcmp(str_table_get(t->val_idx), word) == 0;
}

// `name:`の後ろが`pub:` `inline:<` `inline:(`で始まるなら1
// `inline:型`(ジェネリックでない)は型のノードとして読むので含めない
int has_def_prefix(const struct Parser* self) {
    if (is_word_colon(self, "pub")) {
        return 1;
    }
    return is_word_colon(self, "inline") && self->idx + 2 < self->tkns_len &&
        (self->tkns[self->idx + 2].kind == TK_LAngleBracket ||
            self->tkns[self->idx + 2].kind == TK_LParen);
}

// `name:pub:inline:<T>T(..)` の形の定義。`pub`は一番左にだけ書ける
// 構造体は`name:pub:struct` `name:pub:<T>struct`
void parse_prefixed_def(struct Parser* self, const NodeIdx name_idx, const int allow_struct) {
    int is_pub = 0;
    if (is_word_colon(self, "pub")) {
        is_pub = 1;
        advance_tkn(self);
        advance_tkn(self);
    }
    // `inline:`を型より外側に付ける。名前のidxが UINT32_MAX なら`inline`はない
    NodeIdx inline_idx = UINT32_MAX;
    if (is_word_colon(self, "inline")) {
        inline_idx = current_tkn(self)->val_idx;
        advance_tkn(self);
        advance_tkn(self);
    }

    // `pub:inline:inline:` のような2つ目の`inline`
    if (inline_idx != UINT32_MAX && is_word_colon(self, "inline")) {
        LOG_ERR("`inline`は1つだけです: %s", str_table_get(name_idx));
        exit(1);
    }

    const struct Tkn* t = current_tkn(self);
    TryNull(t);
    const struct Tkn* next = peek_tkn(self);

    const int is_struct = (t->kind == TK_LAngleBracket && is_generic_struct(self)) ||
        (t->kind == TK_Ident && strcmp(str_table_get(t->val_idx), "struct") == 0 &&
            next != NULL && next->kind == TK_LBrace);
    if (is_struct) {
        if (!allow_struct || inline_idx != UINT32_MAX) {
            LOG_ERR("構造体の定義には使えない修飾です: %s", str_table_get(name_idx));
            exit(1);
        }
        // 構造体はどこからでも`use`できるので、`pub`は読むだけ
        if (t->kind == TK_Ident) {
            advance_tkn(self);
        }
        parse_struct(self, name_idx);
        return;
    }

    const uint32_t funcs_len = self->func_nodes.node_len;
    if (t->kind == TK_LAngleBracket) {
        parse_generic_def(self, name_idx);
    } else if (t->kind == TK_LParen) {
        make_param_node(self, name_idx, (NodeIdx)push_nodes(&self->nodes, NullTy, 0, 0));
    } else if (t->kind == TK_Ident || t->kind == TK_LBracket) {
        const NodeIdx ty_idx = parse_value_ty_node(self);
        t = current_tkn(self);
        TryNull(t);
        if (t->kind == TK_LParen || t->kind == TK_LBrace) {
            make_param_node(self, name_idx, ty_idx);
        }
    }

    // 関数は本体を読み終わってから追加するので、最後の要素がこの定義
    if (self->func_nodes.node_len == funcs_len) {
        LOG_ERR("`pub:` `inline:<..>`は関数の定義にだけ付けられます: %s", str_table_get(name_idx));
        exit(1);
    }
    NodeIdx* ret_ty = &self->func_nodes.ret_ty_idx[self->func_nodes.node_len - 1];
    if (inline_idx != UINT32_MAX) {
        *ret_ty = (NodeIdx)push_nodes(&self->nodes, ModifierTy, *ret_ty, inline_idx);
    }
    if (is_pub) {
        *ret_ty = (NodeIdx)push_nodes(&self->nodes, PubTy, *ret_ty, UINT32_MAX);
    }
}

// 呼び出し元では、必ずトークンが TK_Identでなければいけない
// 引数`def_name_idx`は定義の名前 
int parse_def_syntax(struct Parser* self, const int def_name_idx) {
    TryNull(current_tkn(self));
    if (GET_TKN_KIND(self) != TK_Colon) {
        LOG_ERR("：がありません");
        return PE_DefSynColonNotFound;
    }
    self->idx++;
    TryNull(current_tkn(self));

    if (has_def_prefix(self)) {
        parse_prefixed_def(self, def_name_idx, 1);
        return 0;
    }

    switch (GET_TKN_KIND(self)) {
        case TK_LAngleBracket:
            parse_generic_def(self, def_name_idx);
            break;
        case TK_LBrace:
            // スコープ型
            parse_scope_ty(self, def_name_idx, NULL, 1);
            break;
        case TK_LParen: {
            const NodeIdx ret_ty_idx = (NodeIdx)push_nodes(&self->nodes, NullTy, 0, 0);
            advance_tkn(self);
            // 関数のノードを作成
            assemble_func_node(self, def_name_idx, parse_func_param_syntax(self), ret_ty_idx);
            }    
            break;
        case TK_Ident:
            const NodeIdx ty_name_idx = current_tkn(self)->val_idx;

            // ここはトップレベルなのでラベルは定義できない
            if (strcmp(str_table_get(ty_name_idx), "label") == 0) {
                LOG_ERR("ラベルは関数の中でだけ定義できます: %s", str_table_get(def_name_idx));
                exit(1);
            }

            if (strcmp(str_table_get(ty_name_idx), "struct") == 0 &&
                peek_tkn(self) != NULL && peek_tkn(self)->kind == TK_LBrace) {
                advance_tkn(self);
                parse_struct(self, def_name_idx);
                break;
            }

            if (strcmp(str_table_get(ty_name_idx), "jmp") == 0) {
                LOG_ERR("`jmp`は関数の中でだけ使えます: %s", str_table_get(def_name_idx));
                exit(1);
            }

            if (strcmp(str_table_get(ty_name_idx), "asm") == 0 &&
                peek_tkn(self) != NULL && peek_tkn(self)->kind == TK_LBrace) {
                LOG_ERR("`asm`は関数の中でだけ使えます: %s", str_table_get(def_name_idx));
                exit(1);
            }

            const NodeIdx ty_idx = parse_value_ty_node(self);
            TryNull(current_tkn(self));
            const enum TknKind k = current_tkn(self)->kind;
            if (k == TK_LParen || k == TK_LBrace) {
                make_param_node(self, def_name_idx, ty_idx);
                return 0;
            }
            int def_idx = push_nodes(&self->nodes, DefVar, def_name_idx, ty_idx);
            // メモリのエラーのため、-1を返す
            if (def_idx == -1) return -1;
            break;
        default:
            LOG_ERR("対応していないトークン");
            exit(1);
    }

    return 0;
}