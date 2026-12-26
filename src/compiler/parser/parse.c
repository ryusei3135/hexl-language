#include "tkn.h"
#include "common.h"
#include "parse.h"

#include "expr/expr.h"
#include "node/node_mem.h"



int init_parser(struct Parser* self, const struct Tkn* tkns, const size_t tkns_len) {
    self->tkns = tkns;
    self->tkns_len = tkns_len;

    self->idx = 0;
    self->generic_struct_idx = -1;
    self->fn_generics = NULL;
    if (init_scopes(&self->scopes) == -1) {
        return -1;
    }
    if (init_nodes(&self->nodes) == -1) {
        return -1;
    }
    if (init_func_nodes(&self->func_nodes) == -1) {
        return -1;
    }
    if (init_struct_def_node(&self->struct_nodes) == -1) {
        return -1;
    }
    return 0;
}

void del_parser(struct Parser* self) {
    self->tkns_len = 0;
    self->idx = 0;
}


void parser(struct Parser* self) {
    for(;;) {
        const struct Tkn* now_tkn = current_tkn(self);

        if (now_tkn == NULL)
            return;

        switch (now_tkn->kind) {
            case TK_Ident:
                advance_tkn(self);
                parse_def_syntax(self, now_tkn->val_idx);
                break;
            default:
                LOG_ERR("このトークンは使えません %s", TK_NAME[now_tkn->kind]);
                exit(1);
        }
    }
}