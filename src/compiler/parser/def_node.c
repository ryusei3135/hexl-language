/*
*  構造体や関数のなどの定義する構文のトークンをノードへ
*  変換する関数
*/

#include "parse.h"
#include "tkn.h"
#include "expr/expr.h"


// この関数を呼ぶときは必ずidentから始まることが前提
// 関数の引数の定義を処理する関数
// 関数が終わるときは、呼び出し元で`{`がcurrent_tknで取得できる
static NodeIdx parse_func_param_syntax(struct Parser* self) {
    int param_name_idx = -1;
    int left = 0;

    do {
        const struct Tkn* t = current_tkn(&self->nodes);
        TryNull(t);

        switch (t->kind) {
            case TK_Ident:
                if (param_name_idx != -1) {
                    LOG_ERR("Identの次にIdentは 引数では来ません");
                    exit(1);
                } else {
                    param_name_idx = t->val_idx;
                    advance_tkn(&self->nodes);
                }
                break;
            case TK_Colon:
                if (param_name_idx == -1) {
                    LOG_ERR("引数の名前がありません");
                    exit(1);
                } else {
                    advance_tkn(&self->nodes);
                    const NodeIdx ty_idx = parse_ty_node(self);
                    left = push_nodes(&self->nodes, Param, param_name_idx, ty_idx);
                    param_name_idx = -1;
                }
                break;
            case TK_Comma:
                //
            case TK_RParen:
                advance_tkn(&self->nodes);
                if (param_name_idx == -1 && left == 0) 
                    return push_nodes(&self->nodes, NullParam, 0, 0);
                break;
        }
    } while (1);
}

// 呼び出し元では、必ずトークンが TK_Identでなければいけない
// 引数`def_name_idx`は定義の名前 
enum ParserErrs parse_def_syntax(struct Parser* self, const int def_name_idx) {
    if (GET_TKN_KIND(self) != TK_Colon) {
        return PE_DefSynColonNotFound;
    }
    self->idx++;

    switch (GET_TKN_KIND(self)) {
        case TK_LBrace:
            parse_scope_expr(self);
        case TK_LParen:
            //
        case TK_Ident:
            parse_ty_node(self);
        default:
            LOG_ERR("対応していないトークン");
    }

    return PE_NOT_ERR;
}