

#include "common.h"
#include "parse.h"
#include "compiler/lex/lex.h"
#include "parse.h"
#include "debug/debug.h"


static int run(const char* src, size_t len) {
    if (lexer(src, len) == -1) {
        return -1;
    }
    const struct Tkn* t = lex_tkns();

    struct Parser parser_data;
    if (init_parser(&parser_data, t, lex_tkns_len()) == -1) {
        lex_del();
        del_str_table();
        return -1;
    }

    parser(&parser_data);
    print_nodes(&parser_data.nodes);
    // for (int i = 0; i < lex_tkns_len(); i++) {
    //     if (t[i].val_idx >= 0) {
    //         printf("%-10s \"%s\"\n", TK_NAME[t[i].kind], str_table_get(t[i].val_idx));
    //     }
    //     else {
    //         printf("%s\n", TK_NAME[t[i].kind]);
    //     }
    // }
    lex_del();
    del_str_table();
    del_parser(&parser_data);
    return 0;
}

int main(void) {
    FILE* file = fopen("test.hexl", "rb");
    if (file == NULL) {
        perror("test.hexl");
        return 1;
    }

    if (fseek(file, 0, SEEK_END) != 0) {
        perror("test.hexl");
        fclose(file);
        return 1;
    }
    long file_size = ftell(file);
    if (file_size < 0) {
        perror("test.hexl");
        fclose(file);
        return 1;
    }
    if ((uintmax_t)file_size >= (uintmax_t)SIZE_MAX) {
        fprintf(stderr, "test.hexl: file is too large\n");
        fclose(file);
        return 1;
    }
    if (fseek(file, 0, SEEK_SET) != 0) {
        perror("test.hexl");
        fclose(file);
        return 1;
    }

    size_t len = (size_t)file_size;
    char* src = (char*)malloc(len + 1);
    if (src == NULL) {
        fprintf(stderr, "test.hexl: out of memory\n");
        fclose(file);
        return 1;
    }
    if (fread(src, 1, len, file) != len) {
        if (ferror(file)) {
            perror("test.hexl");
        } else {
            fprintf(stderr, "test.hexl: unexpected end of file\n");
        }
        free(src);
        fclose(file);
        return 1;
    }
    if (fclose(file) != 0) {
        perror("test.hexl");
        free(src);
        return 1;
    }

    src[len] = '\0';
    int rc = run(src, len);
    free(src);
    return rc == 0 ? 0 : 1;
}