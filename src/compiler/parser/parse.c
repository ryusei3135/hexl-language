#include "tkn.h"
#include "common.h"
#include "parse.h"

#include "expr/expr.h"



int init_parser(struct Parser* self, const struct Tkn* tkns, const size_t tkns_len) {
    self->tkns = tkns;
    self->tkns_len = tkns_len;

    self->idx = 0;
    return init_nodes(&self->nodes);
}

void del_parser(struct Parser* self) {
    self->tkns_len = 0;
    self->idx = 0;
    del_nodes(&self->nodes);
}


void parser(struct Parser* self) {
    const struct Tkn* now_tkn = next_tkn(self);
    switch (now_tkn->kind) {
        case TK_Ident:
            //
        default:    
            LOG_ERR("このトークンは使えません %s", TK_NAME[now_tkn->kind]);
    }
}