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

// 関数の名前のidxと引数のノードがあるidxをもらい関数のノードを作成する
static inline void assemble_func_node(
    struct Parser* self, 
    const NodeIdx def_name_idx, 
    const NodeIdx param_idx,
    const NodeIdx ret_ty_idx
) {
    int body;
    // 戻り値の型がない `name: (params) {}` は、型の定義にもなる
    if (self->nodes.kind[ret_ty_idx] == NullTy) {
        // `(params): {}` とも書ける
        const struct Tkn* t = current_tkn(self);
        if (t != NULL && t->kind == TK_Colon) {
            advance_tkn(self);
        }
        body = parse_param_body(self, def_name_idx, param_idx);
        if (body < 0) {
            return;
        }
    } else {
        body = parse_scope_expr(self);
    }
    // 関数のノードを作成
    push_func_nodes(&self->func_nodes, def_name_idx, param_idx, body, ret_ty_idx);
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
        } else if (count == 0) {
            ty = (NodeIdx)push_nodes(&self->nodes, NullTy, 0, 0);
        } else {
            LOG_ERR("型を省略できるのは第1引数だけです: %s", str_table_get(name));
            exit(1);
        }
        const int param = push_nodes(&self->nodes, Param, name, ty);
        tree = tree < 0 ? param : push_nodes(&self->nodes, ParamBranch, (NodeIdx)tree, (NodeIdx)param);
        count++;
    }
    return tree < 0 ? make_null_param_node(self) : (NodeIdx)tree;
}

// `<T, U>` を読んで、作成中の構造体にジェネリックのノードを追加する (current_tknは`<`)
static void parse_generic_params(struct Parser* self, const int struct_idx) {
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
        if (find_struct_generic_ty(self, struct_idx, name) >= 0) {
            LOG_ERR("ジェネリックが重複しています: %s", str);
            exit(1);
        }
        const int node = push_nodes(&self->nodes, Generic, name,
            self->struct_nodes.generic_len[struct_idx]);
        if (node < 0 || add_struct_generic_ty(&self->struct_nodes, node) == ErrMemAllocFailed) {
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
    const int struct_idx = make_new_struct(&self->struct_nodes, struct_name);

    if (struct_idx < 0) {
        exit(1);
    }

    TryNull(current_tkn(self));
    if (GET_TKN_KIND(self) == TK_LAngleBracket) {
        parse_generic_params(self, struct_idx);
        const struct Tkn* t = current_tkn(self);
        TryNull(t);
        if (t->kind != TK_Ident || strcmp(str_table_get(t->val_idx), "struct") != 0) {
            LOG_ERR("`<..>`の後には`struct`が必要です");
            exit(1);
        }
        advance_tkn(self);
    }
    self->generic_struct_idx = struct_idx;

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

        NodeIdx ty;
        TryNull(current_tkn(self));
        if (GET_TKN_KIND(self) == TK_LParen) {
            ty = (NodeIdx)push_nodes(&self->nodes, NullTy, 0, 0);
        } else {
            ty = parse_value_ty_node(self);
        }
        TryNull(current_tkn(self));
        if (GET_TKN_KIND(self) != TK_LParen && GET_TKN_KIND(self) != TK_LBrace) {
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
        const int body = parse_scope_expr(self);
        push_func_nodes(&self->func_nodes, (NodeIdx)func_name, params, (NodeIdx)body, ty);
    }
    
    make_struct_padding(self, struct_idx);
    self->generic_struct_idx = -1;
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

// `<T, U>` を読んでGenericノードを`out`に集める (current_tknは`<`)
static void parse_func_generics(struct Parser* self, struct Scopes* out) {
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

void parse_generic_def(struct Parser* self, const NodeIdx name_idx) {
    if (is_generic_struct(self)) {
        parse_struct(self, name_idx);
        return;
    }

    struct Scopes generics;
    if (init_scopes(&generics) == -1) {
        exit(1);
    }
    parse_func_generics(self, &generics);
    self->fn_generics = &generics;

    // 戻り値の型は省略できる
    TryNull(current_tkn(self));
    const NodeIdx ret_ty = GET_TKN_KIND(self) == TK_LParen
        ? (NodeIdx)push_nodes(&self->nodes, NullTy, 0, 0)
        : parse_value_ty_node(self);

    TryNull(current_tkn(self));
    NodeIdx params;
    if (GET_TKN_KIND(self) == TK_LParen) {
        advance_tkn(self);
        params = parse_func_param_syntax(self);
    } else {
        params = make_null_param_node(self);
    }
    // `(params): {}` とも書ける
    if (current_tkn(self) != NULL && GET_TKN_KIND(self) == TK_Colon) {
        advance_tkn(self);
    }
    const int body = parse_scope_expr(self);
    if (body < 0) {
        exit(1);
    }
    self->fn_generics = NULL;

    const int list = push_scope_node(self, &generics);
    del_scopes(&generics);
    if (push_func_nodes(&self->func_nodes, name_idx, params, (NodeIdx)body, ret_ty) == ErrMemAllocFailed) {
        LOG_ERR("関数の追加に失敗しました");
        exit(1);
    }
    self->func_nodes.generics[self->func_nodes.node_len - 1] = (NodeIdx)list;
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
            if (strcmp(str_table_get(current_tkn(self)->val_idx), "struct") == 0 &&
                peek_tkn(self) != NULL && peek_tkn(self)->kind == TK_LBrace) {
                advance_tkn(self);
                parse_struct(self, def_name_idx);
                break;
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