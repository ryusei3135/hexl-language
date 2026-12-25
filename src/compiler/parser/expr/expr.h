#pragma once

#include "node.h"
#include "parse.h"

NodeIdx parse_expr_add(struct Parser* self);

// scope.c
int parse_scope_expr(struct Parser* self);
int parse_scope_ty(struct Parser* self, const NodeIdx name_idx, struct Scopes* stmts);

// def_node.c
void make_param_node(struct Parser* self, const NodeIdx def_name_idx, const NodeIdx ret_ty_idx);

// EOFならコンパイルエラー
#define TryNullExit(p)\
    do {\
        if ((p) == NULL) {\
            exit(1);\
        }\
    } while (0)
