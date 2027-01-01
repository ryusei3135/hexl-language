#pragma once

#include <stddef.h>
#include <stdint.h>

/*
*  ソース上の位置。`Tkn`とは別の配列で、同じ順番に持つ
*/
struct Span {
    // ファイル先頭からのバイト位置 [start, end)
    uint32_t start;
    uint32_t end;
    // 1から数える行番号。0は位置なし
    uint32_t line;
    // `diag_add_file`の番号
    uint32_t file;
};

// ファイルを登録して番号を返す。`src`はコピーする。失敗は -1
int diag_add_file(const char* name, const char* src, size_t len);

// パース中は`*idx`のトークンを今の位置にする。`len`はそのファイルの終わり
void diag_use_tokens(const struct Span* spans, const size_t* idx, const size_t* len);
// パースが終わったら、位置は`diag_set`で指定する
void diag_end_tokens(void);

void diag_set(struct Span span);
// 今の位置。エラーを表示する場所
struct Span diag_current(void);
// 最後に読んだトークンの位置。ノードを作るときに使う
struct Span diag_last(void);

// `span`の位置を付けてエラーを表示する
void diag_error_at(struct Span span, const char* fmt, ...)
    __attribute__((format(printf, 2, 3)));
// `LOG_ERR`の本体。位置が分からなければコンパイラ側の場所だけを表示する
void diag_log(const char* c_file, int c_line, const char* func, const char* fmt, ...)
    __attribute__((format(printf, 4, 5)));
