#include <stdio.h>
#include <string.h>

#include "common.h"
#include "compiler/lex/lex.h"

static int run(const char* src) {
    int rc = lexer(src, strlen(src));
    const struct Tkn* t = lex_tkns();
    for (int i = 0; i < lex_tkns_len(); i++) {
        if (t[i].val_idx >= 0) {
            printf("%-10s \"%s\"\n", TK_NAME[t[i].kind], str_table_get(t[i].val_idx));
        }
        else          printf("%s\n", TK_NAME[t[i].kind]);
    }
    lex_del();
    return rc;
}

int main() {
    //
}