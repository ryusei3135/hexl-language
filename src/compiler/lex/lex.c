#include "lex.h"


#define LEX_STORE_VAL 8


struct Lexer {
    int store_len;
    int store_cap;
    enum CharType last_chr_kind;
    char* store_chr;
};

// 構造体の初期化と消去する関数
static struct Lexer lex;

static void lex_init() {
    lex.store_len = 0;
    lex.store_cap = LEX_STORE_VAL;
    lex.last_chr_kind = CT_OTHER;
    lex.store_chr = (char*)malloc(sizeof(char) * LEX_STORE_VAL);
}

static void lex_del() {
    free(lex.store_chr);
}

// lex構造体のstore_chrに文字を追加
// 
static int push_chr(const char c) {
    if (lex.store_cap <= lex.store_len) {
        char* tmp = (char*)realloc(lex.store_chr, sizeof(char)*(lex.store_cap+LEX_STORE_VAL));
        if (tmp == NULL) {
            return 0;
        }

        lex.store_chr = tmp;
        lex.store_cap += 5;
    }
    lex.store_chr[lex.store_len] = c;
    lex.store_len++;
    return 1;
}


#define SET_RESULT_VAL(kind)\
    result = (kind);\
    break;

static enum TknKind resolve_symbol_chr() {
    enum TknKind result;

    switch (*lex.store_chr) {
        case '(':
            SET_RESULT_VAL(TK_LParen);
        case ')':
            SET_RESULT_VAL(TK_RParen);
        case '{':
            SET_RESULT_VAL(TK_LBrace);
        case '}':
            SET_RESULT_VAL(TK_RBrace);
        case ':':
            SET_RESULT_VAL(TK_Colon);
    }
}

static void make_tkn() {
    switch (lex.last_chr_kind) {
        case CT_SYMBOL:
            break;
        case CT_ALPHA:
            break;
        case CT_LINE:
            break;
        case CT_SPACE:
            break;
        default:
            break;
    }
}

// 字句解析機のメイン
void lexer(const char* content, const size_t len) {
    lex_init();

    for (size_t idx = 0;len > idx;idx++) {
        char current_chr = *content;
        enum CharType chr_kind = table[(int)current_chr];

        // idxが一以上かつ前回と今回の文字の種類が違うならtrue
        if (idx && chr_kind != lex.last_chr_kind) {
            //
        }

        push_chr(current_chr);
        lex.last_chr_kind = chr_kind;
    }

    lex_del();
}