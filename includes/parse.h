#pragma once

#include "common.h"
#include "tkn.h"
#include "node.h"

enum ParserErrs: int {
    // これを返した場合、エラーがなかった
    PE_NOT_ERR = 0,
    PE_DefSynColonNotFound = -1,

    PE_NotFoundLBraceScopeStart = -2,
};


struct Parser {
    const struct Tkn* tkns;
    size_t tkns_len;
    size_t idx;

    struct Nodes nodes;
    struct Scopes scopes;
    struct FuncNodes func_nodes;
    struct StructDefNodes struct_nodes;

    // パース中の構造体か関数のジェネリックのノード。外では NULL
    const struct Scopes* generics;

    // ラベルの名前のidx, ラベルが定義されているか調べる
    uint32_t* label_str_idx;
    // ラベルのidを生成するときに何個目かをカウントする
    uint32_t label_id;
    uint32_t label_cap;
    uint32_t label_len;
};


// Parserから現在のidxのトークンの種類を取得するマクロ
#define GET_TKN_KIND(self) ((self)->tkns[(self)->idx].kind)

// Tknが入ってくる想定、nullならpanic
#define TryNull(result)\
    if ((result) == NULL) {\
        LOG_ERR("tkn EOF");\
        exit(1);\
    }

// tkn_mnger.c
const struct Tkn* next_tkn(struct Parser* self);
const struct Tkn* current_tkn(const struct Parser* self);
const struct Tkn* peek_tkn(const struct Parser* self);
// ただトークンを進めるだけの関数
int advance_tkn(struct Parser* self);
int back_tkn(struct Parser* self);

// ty_node.c

// 呼び出し元では必ず`:`が来ている前提で、`current_tkn`からは
// identが来る前提の関数
// 変数や引数などの型のノードを作る関数
NodeIdx parse_ty_node(struct Parser* self);
// `parse_ty_node`と同じだが、`ret`型は使えない場所(引数、戻り値の型など)で使う
NodeIdx parse_value_ty_node(struct Parser* self);
// `<int, ..>`を読んで型引数のScopeNodeを返す。呼び出し時も戻り時もcurrent_tknは括弧(`<`と`>`)
NodeIdx parse_generic_args(struct Parser* self);

int parse_def_syntax(struct Parser* self, const int def_name_idx);

int init_parser(struct Parser*restrict self, const struct Tkn*restrict tkns, const size_t tkns_len);
void del_parser(struct Parser* self);
void parser(struct Parser*);

int push_label_idx(struct Parser* self, const NodeIdx label_str_idx);