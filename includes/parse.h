#pragma once

#include "common.h"
#include "tkn.h"
#include "node.h"

enum ParserErrs {
    PE_DefSynColonNotFound,

    PE_NotFoundLBraceScopeStart,
    // これを返した場合、エラーがなかった
    PE_NOT_ERR,
};



struct Parser {
    const struct Tkn* tkns;
    size_t tkns_len;
    size_t idx;

    struct Nodes nodes;
};

// Parserから現在のidxのトークンの種類を取得するマクロ
#define GET_TKN_KIND(self) ((self)->tkns[(self)->idx].kind)

// tkn_mnger.c
const struct Tkn* next_tkn(struct Parser* self);
const struct Tkn* current_tkn(struct Parser* self);


enum ParserErrs parse_def_syntax(struct Parser* self, const int def_name_idx);

int init_parser(struct Parser* self, const struct Tkn* tkns, const size_t tkns_len);
void del_parser(struct Parser* self);
void parser(struct Parser*);