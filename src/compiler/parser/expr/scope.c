#include "parse.h"
#include "expr.h"


enum ParserErrs parse_scope_expr(struct Parser* self) {
    if (GET_TKN_KIND(self) != TK_LBrace) {
        LOG_ERR("{がない");
        return PE_NotFoundLBraceScopeStart;
    }
}