#include "tkn.h"
#include "common.h"
#include "parse.h"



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
    for (size_t i = 0; i < tkns_len; i++) {
        switch (tkns[i].kind) {
            case TK_Ident:
                str_table_get(tkns[i].val_idx);
                break;
            default:
                //
        }
        // if (tkns[i].val_idx >= 0) {
        //     printf("%-10s \"%s\"\n", TK_NAME[tkns[i].kind], str_table_get(tkns[i].val_idx));
        // }
        // else {
        //     printf("%s\n", TK_NAME[tkns[i].kind]);
        // }
    }
}