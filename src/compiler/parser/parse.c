#include "tkn.h"
#include "common.h"
#include "parse.h"

#include "expr/expr.h"



int init_parser(struct Parser* self, const struct Tkn* tkns, const size_t tkns_len) {
    self->tkns = tkns;
    self->tkns_len = tkns_len;

    self->idx = 0;
    if (init_scopes(&self->nodes) == -1)return -1;
    return init_nodes(&self->nodes);
}

void del_parser(struct Parser* self) {
    self->tkns_len = 0;
    self->idx = 0;
    del_nodes(&self->nodes);
    del_scopes(&self->scopes);
}


void parser(struct Parser* self) {
    do {
        const struct Tkn* now_tkn = current_tkn(self);

        switch (now_tkn->kind) {
            case TK_Ident:
                parse_def_syntax(self, now_tkn->val_idx);
                break;
            default:
                LOG_ERR("このトークンは使えません %s", TK_NAME[now_tkn->kind]);
        }
    } while (1);
}