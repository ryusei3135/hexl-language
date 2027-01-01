/*
*  エラーメッセージとソース上の位置
*/

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "span.h"


#define MAX_FILES 64

static struct {
    char* name;
    char* src;
    size_t len;
} files[MAX_FILES];
static uint32_t files_len = 0;

static const struct Span* tkn_spans = NULL;
static const size_t* tkn_idx = NULL;
static const size_t* tkn_len = NULL;
static struct Span current = {0};


int diag_add_file(const char* name, const char* src, size_t len) {
    if (files_len >= MAX_FILES) {
        return -1;
    }
    char* name_copy = strdup(name);
    char* src_copy = (char*)malloc(len + 1);
    if (name_copy == NULL || src_copy == NULL) {
        free(name_copy);
        free(src_copy);
        return -1;
    }
    memcpy(src_copy, src, len);
    src_copy[len] = '\0';
    files[files_len].name = name_copy;
    files[files_len].src = src_copy;
    files[files_len].len = len;
    return (int)files_len++;
}

void diag_use_tokens(const struct Span* spans, const size_t* idx, const size_t* len) {
    tkn_spans = spans;
    tkn_idx = idx;
    tkn_len = len;
}

void diag_end_tokens(void) {
    tkn_spans = NULL;
    current = (struct Span){0};
}

void diag_set(struct Span span) {
    current = span;
}

static struct Span token_at(size_t i) {
    if (*tkn_len == 0) {
        return (struct Span){0};
    }
    return tkn_spans[i < *tkn_len ? i : *tkn_len - 1];
}

struct Span diag_current(void) {
    return tkn_spans != NULL ? token_at(*tkn_idx) : current;
}

struct Span diag_last(void) {
    if (tkn_spans == NULL) {
        return current;
    }
    return token_at(*tkn_idx > 0 ? *tkn_idx - 1 : 0);
}

// `file:line:col: error: msg` と、その行と`^~~~`を表示する
static void print_error(const struct Span span, const char* fmt, va_list args) {
    const int known = span.line != 0 && span.file < files_len;
    size_t begin = 0;
    size_t end = 0;
    size_t start = 0;
    if (known) {
        const char* src = files[span.file].src;
        const size_t len = files[span.file].len;
        start = span.start < len ? span.start : len;
        begin = start;
        while (begin > 0 && src[begin - 1] != '\n') {
            begin--;
        }
        end = start;
        while (end < len && src[end] != '\n' && src[end] != '\r') {
            end++;
        }
        // 列は文字数で数える(UTF-8の後続バイトは数えない)
        size_t col = 1;
        for (size_t i = begin; i < start; i++) {
            col += (src[i] & 0xC0) != 0x80;
        }
        fprintf(stderr, "%s:%u:%zu: ", files[span.file].name, span.line, col);
    }
    fprintf(stderr, "error: ");
    vfprintf(stderr, fmt, args);
    fputc('\n', stderr);
    if (!known) {
        return;
    }

    const char* src = files[span.file].src;
    fprintf(stderr, "%5u | %.*s\n      | ", span.line, (int)(end - begin), src + begin);
    for (size_t i = begin; i < start; i++) {
        if ((src[i] & 0xC0) != 0x80) {
            fputc(src[i] == '\t' ? '\t' : ' ', stderr);
        }
    }
    // 複数行にわたるときは、最初の行の終わりまで
    const size_t stop = span.end < end ? span.end : end;
    fputc('^', stderr);
    for (size_t i = start + 1; i < stop; i++) {
        if ((src[i] & 0xC0) != 0x80) {
            fputc('~', stderr);
        }
    }
    fputc('\n', stderr);
}

void diag_error_at(struct Span span, const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    print_error(span, fmt, args);
    va_end(args);
}

void diag_log(const char* c_file, int c_line, const char* func, const char* fmt, ...) {
    const struct Span span = diag_current();
    va_list args;
    va_start(args, fmt);
    if (span.line == 0) {
        fprintf(stderr, "[%s:%d (%s)] ", c_file, c_line, func);
        vfprintf(stderr, fmt, args);
        fputc('\n', stderr);
    } else {
        print_error(span, fmt, args);
        // コンパイラを直すときのための場所
        if (getenv("HEXL_DEBUG") != NULL) {
            fprintf(stderr, "      = [%s:%d (%s)]\n", c_file, c_line, func);
        }
    }
    va_end(args);
}
