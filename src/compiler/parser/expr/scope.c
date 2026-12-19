#include "parse.h"
#include "expr.h"


int parse_scope_expr(struct Parser* self) {
    if (GET_TKN_KIND(self) != TK_LBrace) {
        LOG_ERR("{がない");
        return PE_NotFoundLBraceScopeStart;
    }
    struct Scopes scope;

    do {
        const struct Tkn* now_tkn = next_tkn(self);
        NodeIdx idx;
        advance_tkn(self);

        switch (now_tkn->kind) {
            case TK_RET:
                idx = parse_expr_add(self);
                int result = push_nodes(&self->nodes, Return, idx, 0);
                if (result == -1) return -1;
                idx = (NodeIdx)result;
                break;
            case TK_RBrace:
                // スコープが終了した
            default:
                LOG_ERR("対応していないトークン %s", TK_NAME[now_tkn->kind]);
        }
    } while(1);
}