#include "tkn.h"
#include "common.h"
#include "parse.h"

#include "expr/expr.h"
#include "node/node_mem.h"



int init_parser(struct Parser* self, const struct Tkn* tkns, const size_t tkns_len) {
    self->tkns = tkns;
    self->tkns_len = tkns_len;

    self->idx = 0;
    self->generics = NULL;
    if (init_scopes(&self->scopes) == ErrMemAllocFailed) {
        return ErrMemAllocFailed;
    }
    if (init_nodes(&self->nodes) == ErrMemAllocFailed) {
        return ErrMemAllocFailed;
    }
    if (init_func_nodes(&self->func_nodes) == ErrMemAllocFailed) {
        return ErrMemAllocFailed;
    }
    if (init_struct_def_node(&self->struct_nodes) == ErrMemAllocFailed) {
        return ErrMemAllocFailed;
    }

    self->label_str_idx = MALLOC_NODE_IDX;
    if (self->label_str_idx == NULL) {
        return ErrMemAllocFailed;
    }
    self->label_cap = INIT_MALLOC_MEM_LEN;
    self->label_len = 0;
    self->label_id = 0;
    return 0;
}


int push_label_idx(struct Parser* self, const NodeIdx label_str_idx) {
    if (self->label_cap <= self->label_len) {
        int new_cap = self->label_cap + INIT_MALLOC_MEM_LEN;
        REALLOC_NODE_IDX(l, self->label_str_idx);

        if (l == NULL) {
            return ErrMemAllocFailed;
        }
        self->label_str_idx = l;
        self->label_cap = new_cap;
    }

    self->label_str_idx[self->label_len] = label_str_idx;
    self->label_len++;
    return 0;
}

void del_parser(struct Parser* self) {
    free(self->label_str_idx);
    self->label_str_idx = NULL;
    ret_scope_del();
    jmp_list_del();
    chain_del();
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