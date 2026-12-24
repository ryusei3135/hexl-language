#include "parse.h"


NodeIdx parse_value_ty_node(struct Parser* self) {
    const NodeIdx ty_idx = parse_ty_node(self);
    if (self->nodes.kind[ty_idx] == RetTy) {
        LOG_ERR("`ret`型はここでは使えません");
        exit(1);
    }
    return ty_idx;
}


// 呼び出し元では必ず`:`が来ている前提で、`current_tkn`からは
// identが来る前提の関数
// 変数や引数などの型のノードを作る関数
// 呼び出し元では、current_tknを実行したときは`=`やほかのトークンになっている
NodeIdx parse_ty_node(struct Parser* self) {
    // 型についている契約の情報を処理するマクロ
    #define CONTR_OR_OWNER(k)\
        do {\
            const struct Tkn* __t = next_tkn(self);\
            TryNull(__t);\
            if (__t->kind != TK_Equal) {\
                LOG_ERR("owner,contrの次には必ず `=`がないといけません -> %s", TK_NAME[__t->kind]);\
                exit(1);\
            }\
            const struct Tkn* _t = next_tkn(self);\
            TryNull(_t);\
            if (_t->kind != TK_Ident) {\
                LOG_ERR("identじゃない %s", TK_NAME[_t->kind]);\
                exit(1);\
            }\
            advance_tkn(self);\
            return push_nodes(&self->nodes, (k), base_ty_idx, _t->val_idx);\
        } while(0);

    const struct Tkn* now_tkn = current_tkn(self);
    TryNull(now_tkn);
    int ty_name_idx = -1;
    int is_pub_ty = -1;
    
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

            if (strcmp(str_table_get(ty_name_idx), "pub") == 0) {
                is_pub_ty = 1;
                const struct Tkn* t = next_tkn(self);
                switch (t->kind) {
                    case TK_Ident:
                        ty_name_idx = t->val_idx;
                        break;
                    default:
                        LOG_ERR("無効なトークン %s", TK_NAME[t->kind]);
                        break;
                }
                // advance_tkn(self);
                break;
            }
            // `ret`はキーワードではなく型。`*`や`owner`などは付けられない
            if (strcmp(str_table_get(ty_name_idx), "ret") == 0) {
                advance_tkn(self);
                return push_nodes(&self->nodes, RetTy, 0, 0);
            }
            break;
        default:
            LOG_ERR("このトークンは型のノードに使えません %s", TK_NAME[now_tkn->kind]);
            exit(1);
    }

    int base_ty_idx = push_nodes(&self->nodes, TyName, ty_name_idx, UINT32_MAX);
    if (is_pub_ty == 1) {
        is_pub_ty = -1;
        base_ty_idx = push_nodes(&self->nodes, PubTy, base_ty_idx, UINT32_MAX);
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
            case TK_CONTR:
                CONTR_OR_OWNER(ContrTy);
            case TK_OWNER:
                CONTR_OR_OWNER(OwnerTy);
            default:
                // ポインタのカウントがあるので、ポインタの型を生成
                if (ptr_count) {
                    return push_nodes(&self->nodes, Ptr, base_ty_idx, ptr_count);
                }
                return base_ty_idx;
        }
    }

    #undef CONTR_OR_OWNER
}