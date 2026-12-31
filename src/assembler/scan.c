/*
*  ソースを文に分けて、compilerのlexerでトークンにする
*
*  compilerのlexerは改行を捨てて、`%` `$` `@` `#` `;` を受け付けない。
*  ここでコメントと文の区切りを処理し、記号で区切った断片をlexerに渡す。
*  lexerは呼ぶたびに文字列テーブルを初期化するので、文字列はすぐに複製する。
*/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "as.h"
#include "../compiler/lex/lex.h"


static void clear_stmt(struct AsStmt* st) {
    for (int i = 0; i < st->len; i++) {
        free(st->tkns[i].text);
    }
    st->len = 0;
}

static int push_tkn(struct Assembler* as, struct AsStmt* st, enum AsTknKind kind, const char* text) {
    if (st->len >= AS_MAX_TKNS) {
        return as_error(as, st->line, "1行が長すぎます");
    }
    char* copy = NULL;
    if (text != NULL) {
        copy = (char*)malloc(strlen(text) + 1);
        if (copy == NULL) {
            return as_error(as, st->line, "メモリの確保に失敗しました");
        }
        strcpy(copy, text);
    }
    st->tkns[st->len++] = (struct AsTkn){.kind = kind, .text = copy};
    return 0;
}

static enum AsTknKind convert_kind(const enum TknKind kind) {
    switch (kind) {
        case TK_Ident:      return AT_Ident;
        case TK_NumLiteral: return AT_Num;
        case TK_StrLiteral: return AT_Str;
        case TK_Dot:        return AT_Dot;
        case TK_Colon:      return AT_Colon;
        case TK_Comma:      return AT_Comma;
        case TK_LParen:     return AT_LParen;
        case TK_RParen:     return AT_RParen;
        case TK_Plus:       return AT_Plus;
        case TK_Minus:      return AT_Minus;
        default:            return AT_Other;
    }
}

// 記号を含まない断片をlexerにかけて、`st`に追加する
static int lex_piece(struct Assembler* as, struct AsStmt* st, const char* s, size_t len) {
    if (len == 0) {
        return 0;
    }
    if (lexer(s, len) == -1) {
        return as_error(as, st->line, "字句解析に失敗しました: %.*s", (int)len, s);
    }
    const struct Tkn* t = lex_tkns();
    for (int i = 0; i < lex_tkns_len(); i++) {
        const char* text = t[i].kind == TK_Ident || t[i].kind == TK_NumLiteral ||
            t[i].kind == TK_StrLiteral ? str_table_get(t[i].val_idx) : NULL;
        // lexerの数値は数字だけなので、`0x1F`は`0`と`x1F`に分かれる
        if (t[i].kind == TK_Ident && st->len > 0 && st->tkns[st->len - 1].kind == AT_Num &&
            strcmp(st->tkns[st->len - 1].text, "0") == 0 && (text[0] == 'x' || text[0] == 'X')) {
            char* joined = (char*)malloc(strlen(text) + 2);
            if (joined == NULL) {
                return as_error(as, st->line, "メモリの確保に失敗しました");
            }
            sprintf(joined, "0%s", text);
            free(st->tkns[st->len - 1].text);
            st->tkns[st->len - 1].text = joined;
            continue;
        }
        if (push_tkn(as, st, convert_kind(t[i].kind), text) == -1) {
            return -1;
        }
    }
    return 0;
}

// `/* */`を空白にする。行番号がずれないように改行は残す
static int blank_block_comments(struct Assembler* as, char* s, size_t len) {
    int line = 1;
    int in_str = 0;
    for (size_t i = 0; i < len; i++) {
        if (s[i] == '\n') {
            line++;
            in_str = 0;
        } else if (in_str) {
            if (s[i] == '\\' && i + 1 < len) i++;
            else if (s[i] == '"') in_str = 0;
        } else if (s[i] == '"') {
            in_str = 1;
        } else if (s[i] == '#') {
            while (i + 1 < len && s[i + 1] != '\n') i++;
        } else if (s[i] == '/' && i + 1 < len && s[i + 1] == '*') {
            const int start = line;
            s[i] = s[i + 1] = ' ';
            for (i += 2; i + 1 < len && !(s[i] == '*' && s[i + 1] == '/'); i++) {
                if (s[i] == '\n') line++;
                else s[i] = ' ';
            }
            if (i + 1 >= len) {
                return as_error(as, start, "コメントが閉じていません");
            }
            s[i] = s[i + 1] = ' ';
            i++;
        }
    }
    return 0;
}

int as_scan(const char* src, size_t len,
    int (*handle)(struct Assembler*, const struct AsStmt*), struct Assembler* as) {
    char* s = (char*)malloc(len + 1);
    if (s == NULL) {
        return as_error(as, 0, "メモリの確保に失敗しました");
    }
    memcpy(s, src, len);
    s[len] = '\0';

    static struct AsStmt st;
    st.len = 0;
    st.line = 1;
    int result = blank_block_comments(as, s, len);
    size_t start = 0;   /* まだlexerに渡していない位置 */
    int in_str = 0;
    for (size_t i = 0; result == 0 && i <= len; i++) {
        const char c = i < len ? s[i] : '\n';
        if (in_str && c != '\n') {
            if (c == '\\' && i + 1 < len) i++;
            else if (c == '"') in_str = 0;
            continue;
        }
        if (c == '"') {
            in_str = 1;
            continue;
        }
        if (c != '\n' && c != ';' && c != '#' && c != '%' && c != '$' && c != '@') {
            continue;
        }
        result = lex_piece(as, &st, s + start, i - start);
        if (result != 0) {
            break;
        }
        if (c == '%' || c == '$' || c == '@') {
            const enum AsTknKind kind = c == '%' ? AT_Percent : c == '$' ? AT_Dollar : AT_At;
            result = push_tkn(as, &st, kind, NULL);
        } else {
            if (c == '#') {
                while (i < len && s[i] != '\n') i++;
            }
            if (st.len > 0) {
                result = handle(as, &st);
                clear_stmt(&st);
            }
            if (c != ';') {
                st.line++;
                in_str = 0;
            }
        }
        start = i + 1;
    }

    clear_stmt(&st);
    lex_del();
    del_str_table();
    free(s);
    return result;
}
