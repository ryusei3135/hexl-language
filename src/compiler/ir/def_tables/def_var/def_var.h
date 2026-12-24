#pragma once


#include "common.h"


struct VarTable {
    // 変数の名前のidx (str_table)
    uint32_t* var_name_idx;
    // 変数を定義するノードのidx
    uint32_t* var_def_idx;
    uint32_t cap;
    uint32_t len;
};


// def_var.c
int init_var_table(struct VarTable* self);
void del_var_table(struct VarTable* self);

int push_var_info(struct VarTable* self, const NodeIdx name_idx, const NodeIdx def_idx);

// var_access.c
int get_var_def_idx(const struct VarTable* self, const NodeIdx name_idx);