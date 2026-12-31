/*
*  使い方: hexas [-o out.o] input.s
*/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "as.h"


// ファイル全体を読む。戻り値は呼び出し側でfreeする
static char* read_file(const char* path, size_t* len) {
    FILE* fp = fopen(path, "rb");
    if (fp == NULL) {
        perror(path);
        return NULL;
    }
    size_t cap = 4096;
    char* buf = (char*)malloc(cap);
    *len = 0;
    while (buf != NULL) {
        *len += fread(buf + *len, 1, cap - *len, fp);
        if (*len < cap) {
            break;
        }
        char* tmp = (char*)realloc(buf, cap *= 2);
        if (tmp == NULL) {
            free(buf);
        }
        buf = tmp;
    }
    if (buf == NULL || ferror(fp)) {
        fprintf(stderr, "%s: 読み込みに失敗しました\n", path);
        free(buf);
        buf = NULL;
    }
    fclose(fp);
    return buf;
}

int assemble_api(const char* file_name) {
    const char* output = "a.o";

    if (file_name == NULL) {
        fprintf(stderr, "usage: %s [-o out.o] input.s\n", file_name);
        return 1;
    }

    size_t len;
    char* src = read_file(file_name, &len);
    if (src == NULL) {
        return 1;
    }
    struct Assembler as;
    if (as_init(&as, file_name) == -1) {
        fprintf(stderr, "as: 初期化に失敗しました\n");
        free(src);
        return 1;
    }
    const int ok = as_scan(src, len, as_statement, &as) == 0 &&
        as_link(&as) == 0 && as_write_object(&as, output) == 0;
    as_del(&as);
    free(src);
    return ok ? 0 : 1;
}
