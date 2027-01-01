#pragma once

/*
*  `ident: use.path name` を解決して、使うファイルを1つのトークン列にまとめる
*/

#include "common.h"
#include "tkn.h"


#define MODULE_MAX 64

struct Module {
    // 実際のファイルの絶対パス (同じファイルを2回読まないため)
    char* path;
    // 定義の名前に付ける接頭辞。起点のファイルは ""、`math/vec.hexl`は "math__vec__"
    char prefix[256];
    // このファイルのトークンは`Program::tkns`の[tkn_start, tkn_end)
    size_t tkn_start;
    size_t tkn_end;
};

struct Program {
    struct Tkn* tkns;
    // `tkns`と同じ順番の位置の情報
    struct Span* spans;
    size_t tkns_len;
    // 使われる側のファイルが先に並ぶ。起点のファイルは最後
    struct Module modules[MODULE_MAX];
    int modules_len;
    // `use`があれば1
    int has_use;
};

// `root_path`を起点に読み込む。`object_mode`では`use`がなくても起点の`_start`を置き換える
// 失敗は-1
int load_program(struct Program* program, const char* root_path, int object_mode);
void del_program(struct Program* program);

// オブジェクトファイルで、`_start`の本体に付ける名前
#define HEXL_START "hexl__start"
