#pragma once


#include "common.h"
#include "ir.h"
#include "node.h"
#include "asmgen.h"
#include "../struct_ir.h"
#include "ssa.h"
#include "../def_tables/def_tables.h"
#include "../mem_store/mem_store.h"


// `gen_expr`関数の戻り値がエラーならエラーを返す
#define TRY_GEN_EXPR(func)\
    do {\
        const int try_r_ = (func);\
        if (try_r_ < 0) {\
            return try_r_;\
        }\
    } while (0)


// VarTableの`var_struct`がこの値ならinline変数。`var_def_idx`は`inline_vars`の番号
#define VAR_INLINE (-2)

// inline変数の式と、定義した時点で見えていた変数
struct InlineVar {
    NodeIdx ty_idx;
    NodeIdx value_idx;
    struct VarTable scope;
};

static struct InlineVar* inline_vars = NULL;
static uint32_t inline_vars_len = 0;

uint32_t label_scope = 0;
uint32_t label_scope_count = 0;

int resolve_def_all_var(
    struct IR*restrict self, 
    const struct Nodes* nodes,
    const NodeIdx stmt_idx,
    const NodeIdx ret_ty_idx,
    NodeIdx*restrict result,
    int*restrict break_loop
);