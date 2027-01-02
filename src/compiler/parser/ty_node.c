#include "parse.h"
#include "expr/expr.h"


// 静的領域の変数の型を表すノードの名前
#define STATIC_TY_NAME "static"

// stackと静的領域の変数の型を生成する関数
static inline NodeIdx parse_mem_ty_node(struct Parser* self) {
    advance_tkn(self);
    const NodeIdx idx = parse_value_ty_node(self);
    NodeIdx mem_len_idx = 0;

    TryNull(current_tkn(self));

try_ty_parse:
    switch (current_tkn(self)->kind) {
        case TK_RBracket:
            advance_tkn(self);
            // 静的領域の変数
            // `.`の後に`ident`が来る場合は静的領域の型の可能性がある
            if (current_tkn(self)->kind == TK_Dot && peek_tkn(self)->kind == TK_Ident) {
                advance_tkn(self);

                const struct Tkn* ident = current_tkn(self);
                TryNull(ident);
                // 静的領域の変数の型を表すノードを生成
                if (strcmp(str_table_get(ident->val_idx), STATIC_TY_NAME) == 0) {
                    // 静的領域の変数の型を生成
                    advance_tkn(self);
                    return push_nodes(&self->nodes, MemStatic, idx, mem_len_idx);
                }
            }
            // スタックに配置する型のノードを生成
            return push_nodes(&self->nodes, MemStack, idx, mem_len_idx);
        // 数字が来る場合はそれは配列の要素数を表すので、rightにstr_tableのidxを入れる
        case TK_NumLiteral:
            if (mem_len_idx != 0) {
                LOG_ERR("`[]`の中に数字が2つ以上あります");
                exit(1);
            }
            mem_len_idx = current_tkn(self)->val_idx;
            advance_tkn(self);
            goto try_ty_parse;
        default:
            LOG_ERR("構文エラー");
            return UINT32_MAX;
    }
}

// 普通の型のノードをｓ生成する関数。`inline`などの修飾子も処理する
static inline NodeIdx parse_normal_ty_node(
    struct Parser*restrict self, 
    const struct Tkn*restrict now_tkn,
    int*restrict ty_name_idx
) {
    // 文字列テーブルからの参照
    *ty_name_idx = now_tkn->val_idx;
    
    // `pub:`は定義の一番左でだけ`parse_prefixed_def`などが読むので、ここに来たら位置が違う
    if (strcmp(str_table_get(*ty_name_idx), "pub") == 0) {
        LOG_ERR("`pub`は定義の一番左に`pub:`と書きます (`name:pub:inline:<T>T(..)`)");
        exit(1);
    }
    // `inline:型`: 呼び出し元(参照元)で展開する。ModifierTy で包む
    // `mut:型`: 再代入できる変数。同じく ModifierTy で包む
    if ((strcmp(str_table_get(*ty_name_idx), "inline") == 0 ||
            strcmp(str_table_get(*ty_name_idx), "mut") == 0) &&
        peek_tkn(self) != NULL && peek_tkn(self)->kind == TK_Colon) {
        advance_tkn(self);
        advance_tkn(self);
        const NodeIdx inner = parse_value_ty_node(self);
        return push_nodes(&self->nodes, ModifierTy, inner, *ty_name_idx);
    }
    // `ret`はキーワードではなく型
    if (strcmp(str_table_get(*ty_name_idx), "ret") == 0) {
        advance_tkn(self);
        return push_nodes(&self->nodes, RetTy, 0, 0);
    }

    return UINT32_MAX;
}

NodeIdx resolve_self_name(const struct Parser* self, const NodeIdx name) {
    if (strcmp(str_table_get(name), "Self") != 0) {
        return name;
    }
    if (self->self_name == UINT32_MAX) {
        LOG_ERR("`Self`は`struct`の中でだけ使えます");
        exit(1);
    }
    return self->self_name;
}

NodeIdx parse_value_ty_node(struct Parser* self) {
    const NodeIdx ty_idx = parse_ty_node(self);
    if (self->nodes.kind[ty_idx] == RetTy) {
        LOG_ERR("`ret`型はここでは使えません");
        exit(1);
    }
    return ty_idx;
}


NodeIdx parse_generic_args(struct Parser* self) {
    struct Scopes args;
    if (init_scopes(&args) == -1) {
        exit(1);
    }
    advance_tkn(self);
    for (;;) {
        if (push_scopes(&args, parse_value_ty_node(self)) < 0) {
            exit(1);
        }
        const struct Tkn* t = current_tkn(self);
        TryNull(t);
        // `>=` は `>` と省略できる`=`
        if (t->kind == TK_RAngleBracket || t->kind == TK_Ge) {
            break;
        }
        if (t->kind != TK_Comma) {
            LOG_ERR("`,`か`>`が必要です %s", TK_NAME[t->kind]);
            exit(1);
        }
        advance_tkn(self);
    }
    const int list = push_scope_node(self, &args);
    del_scopes(&args);
    return (NodeIdx)list;
}

// 呼び出し元では必ず`:`が来ている前提で、`current_tkn`からは
// identが来る前提の関数
// 変数や引数などの型のノードを作る関数
// 呼び出し元では、current_tknを実行したときは`=`やほかのトークンになっている
NodeIdx parse_ty_node(struct Parser* self) {
    // 型についている契約の情報を処理するマクロ

    const struct Tkn* now_tkn = current_tkn(self);
    TryNull(now_tkn);
    int ty_name_idx = -1;
    
    // 型の名前を取得 `ident`出ないならコンパイルエラー
    // `[`ならスタックに配置する型
    switch (now_tkn->kind) {
        // `[]`で型が囲まれているならスタックに配置する型
        case TK_LBracket:
            return parse_mem_ty_node(self);
        case TK_Ident:
            const NodeIdx normal_ty_idx = parse_normal_ty_node(self, now_tkn, &ty_name_idx);
            if (normal_ty_idx != UINT32_MAX) {
                return normal_ty_idx;
            }
            break;
        case TK_LParen:
            LOG_ERR("`(`で始まる型はまだサポートされていません");
            // 関数の引数を生成
            return UINT32_MAX;
        default:
            LOG_ERR("このトークンは型のノードに使えません %s", TK_NAME[now_tkn->kind]);
            exit(1);
    }

    ty_name_idx = (int)resolve_self_name(self, (NodeIdx)ty_name_idx);

    // 構造体のジェネリックと同じ名前なら、そのノードを参照する
    int base_ty_idx = -1;
    if (self->generics != NULL) {
        for (int i = 0; i < self->generics->len; i++) {
            const NodeIdx node = self->generics->idxs[i];
            if (strcmp(str_table_get(self->nodes.left[node]), str_table_get(ty_name_idx)) == 0) {
                base_ty_idx = (int)node;
                break;
            }
        }
    }
    if (base_ty_idx < 0 && peek_tkn(self) != NULL && peek_tkn(self)->kind == TK_LAngleBracket) {
        advance_tkn(self);
        const NodeIdx args = parse_generic_args(self);
        base_ty_idx = push_nodes(&self->nodes, GenericTy, ty_name_idx, args);
    }
    if (base_ty_idx < 0) {
        base_ty_idx = push_nodes(&self->nodes, TyName, ty_name_idx, UINT32_MAX);
    }
    // ポインタの数を数える
    int ptr_count = 0;

    for (;;) {
        const struct Tkn* t = next_tkn(self);
        TryNull(t);

        switch (t->kind) {
            case TK_Asterisk:
                ptr_count++;
                break;
            case TK_StarEq:
                // `*=` は `*` と省略できる`=`。値の位置まで進める
                next_tkn(self);
                return push_nodes(&self->nodes, Ptr, base_ty_idx, ptr_count + 1);
            default:
                // ポインタのカウントがあるので、ポインタの型を生成
                if (ptr_count) {
                    return push_nodes(&self->nodes, Ptr, base_ty_idx, ptr_count);
                }
                return base_ty_idx;
        }
    }

}