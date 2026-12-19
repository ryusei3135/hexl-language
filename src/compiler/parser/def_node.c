/*
*  構造体や関数のなどの定義する構文のトークンをノードへ
*  変換する関数
*/

#include "parse.h"
#include "tkn.h"


enum ParserErrs parse_def_syntax(struct Parser* self) {
    if (GET_TKN_KIND(self) != TK_Colon) {
        return PE_DefSynColonNotFound;
    }
    self->idx++;

    switch (GET_TKN_KIND(self)) {
        case TK_LBrace:
            //
        case TK_LParen:
            //
    }

    return PE_NOT_ERR;
}