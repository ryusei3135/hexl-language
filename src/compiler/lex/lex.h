#pragma once

#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#include <tkn.h>

/* 文字種別（指定された順序） */
enum CharType {
    CT_ALPHA = 0,   /* A-Z a-z */
    CT_NUMBER,      /* 0-9 */
    CT_SYMBOL,      /* 記号 (! " # ... ~) */
    CT_LINE,        /* 改行系 (\n \r \v \f) */
    CT_SPACE,       /* 空白 (' ' \t) */
    CT_OTHER        /* 制御文字, DEL, 0x80以上 */
};

static const char *const CT_NAME[] = {
    "Alpha", "Number", "Symbol", "Line", "Space", "Other"
};

/* 表を見やすくするための短縮名（定義後に undef する） */
#define A CT_ALPHA
#define N CT_NUMBER
#define S CT_SYMBOL
#define L CT_LINE
#define W CT_SPACE
#define O CT_OTHER

/* 分類テーブル（添字 = 文字コード 0x00-0xFF） */
// table.mdに使い方 
static const char table[256] = {
/*        0  1  2  3  4  5  6  7  8  9  A  B  C  D  E  F */
/* 0x00 */ O, O, O, O, O, O, O, O, O, W, L, L, L, L, O, O,
/* 0x10 */ O, O, O, O, O, O, O, O, O, O, O, O, O, O, O, O,
/* 0x20 */ W, S, S, S, S, S, S, S, S, S, S, S, S, S, S, S,
/* 0x30 */ N, N, N, N, N, N, N, N, N, N, S, S, S, S, S, S,
/* 0x40 */ S, A, A, A, A, A, A, A, A, A, A, A, A, A, A, A,
/* 0x50 */ A, A, A, A, A, A, A, A, A, A, A, S, S, S, S, S,
/* 0x60 */ S, A, A, A, A, A, A, A, A, A, A, A, A, A, A, A,
/* 0x70 */ A, A, A, A, A, A, A, A, A, A, A, S, S, S, S, O,
/* 0x80 */ O, O, O, O, O, O, O, O, O, O, O, O, O, O, O, O,
/* 0x90 */ O, O, O, O, O, O, O, O, O, O, O, O, O, O, O, O,
/* 0xA0 */ O, O, O, O, O, O, O, O, O, O, O, O, O, O, O, O,
/* 0xB0 */ O, O, O, O, O, O, O, O, O, O, O, O, O, O, O, O,
/* 0xC0 */ O, O, O, O, O, O, O, O, O, O, O, O, O, O, O, O,
/* 0xD0 */ O, O, O, O, O, O, O, O, O, O, O, O, O, O, O, O,
/* 0xE0 */ O, O, O, O, O, O, O, O, O, O, O, O, O, O, O, O,
/* 0xF0 */ O, O, O, O, O, O, O, O, O, O, O, O, O, O, O, O
};

#undef A
#undef N
#undef S
#undef L
#undef W
#undef O

/* 文字の種別を返す */
static inline enum CharType char_type(int c)
{
    return (enum CharType)table[(unsigned char)c];
}

/*
 * 字句解析を行う。成功で 0、失敗で -1 を返す（失敗時はstderrに行・列つきで理由を出力）。
 * 結果は lex_tkns() / lex_tkns_len() で取得できる。
 * 再度 lexer() を呼ぶと前回の結果は自動的に破棄される。
 */
int lexer(const char* content, const size_t len);

/* 解析結果のトークン列（lex_del() を呼ぶまで有効。lexer() が失敗してもそこまでの結果は読める） */
const struct Tkn* lex_tkns(void);
int lex_tkns_len(void);
// `lex_tkns()`と同じ順番の位置の情報
const struct Span* lex_spans(void);
// 次の`lexer()`で読むファイル(`diag_add_file`の番号)を指定する
void lexer_file(const int file);

// 必ずこの関数を実行すること（成功・失敗どちらでも）
void lex_del(void);
