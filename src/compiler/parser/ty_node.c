#include "parse.h"
#include "expr/expr.h"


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
            advance_tkn(self);
            const NodeIdx idx = parse_value_ty_node(self);

            TryNull(current_tkn(self));
            if (current_tkn(self)->kind == TK_RBracket) {
                advance_tkn(self);
                return push_nodes(&self->nodes, MemStack, idx, 0);
            } else {
                LOG_ERR("構文エラー");
            }
            break;
        case TK_Ident:
            // 文字列テーブルからの参照
            ty_name_idx = now_tkn->val_idx;
            
            // `pub 型`: 後ろの型全体を PubTy で包む
            if (strcmp(str_table_get(ty_name_idx), "pub") == 0) {
                advance_tkn(self);
                const NodeIdx inner = parse_value_ty_node(self);
                return push_nodes(&self->nodes, PubTy, inner, UINT32_MAX);
            }
            // `inline:型`: 呼び出し元(参照元)で展開する。ModifierTy で包む
            // `mut:型`: 再代入できる変数。同じく ModifierTy で包む
            if ((strcmp(str_table_get(ty_name_idx), "inline") == 0 ||
                 strcmp(str_table_get(ty_name_idx), "mut") == 0) &&
                peek_tkn(self) != NULL && peek_tkn(self)->kind == TK_Colon) {
                advance_tkn(self);
                advance_tkn(self);
                const NodeIdx inner = parse_value_ty_node(self);
                return push_nodes(&self->nodes, ModifierTy, inner, ty_name_idx);
            }
            // `ret`はキーワードではなく型
            if (strcmp(str_table_get(ty_name_idx), "ret") == 0) {
                advance_tkn(self);
                return push_nodes(&self->nodes, RetTy, 0, 0);
            }
            break;
        case TK_LParen:
            // 関数の引数を生成
        default:
        back_tkn(self);
            printf("%s hhhhh\n", str_table_get(current_tkn(self)->val_idx));
            LOG_ERR("このトークンは型のノードに使えません %s", TK_NAME[now_tkn->kind]);
            exit(1);
    }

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