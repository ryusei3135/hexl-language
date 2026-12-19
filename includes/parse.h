#pragma once

#include "common.h"
#include "tkn.h"
#include "node.h"

enum ParserErrs {
    PE_DefSynColonNotFound,
    // これを返した場合、エラーがなかった
    PE_NOT_ERR,
};



struct Parser {
    struct Tkn* tkns;
    size_t tkns_len;
    size_t idx;

    struct Nodes nodes;
};


typedef unsigned int NodeIdx;

// Parserから現在のidxのトークンの種類を取得するマクロ
#define GET_TKN_KIND(self) ((self)->tkns[(self)->idx].kind)


enum ParserErrs parse_def_syntax(struct Parser* self);

int init_parser(struct Parser* self, const struct Tkn* tkns, const size_t tkns_len);
void del_parser(struct Parser* self);
void parser(struct Parser*);