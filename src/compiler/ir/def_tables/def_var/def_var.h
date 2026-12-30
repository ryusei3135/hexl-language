#pragma once


#include "common.h"
#include "node.h"


struct VarTable {
    // 変数の名前のidx (str_table)
    uint32_t* var_name_idx;
    // 変数を定義するノードのidx
    uint32_t* var_def_idx;
    // 構造体の変数なら構造体の番号、違えば -1。構造体のとき var_def_idx はbase
    int* var_struct;
    // ポインタの変数なら型(struct_ir.hの`PTR_TY`)、違えば 0
    uint32_t* var_ptr;
    uint32_t cap;
    uint32_t len;
};


// def_var.c
int init_var_table(struct VarTable* self);
void del_var_table(struct VarTable* self);

int push_var_info(struct VarTable* self, const NodeIdx name_idx, const NodeIdx def_idx);

int push_struct_var(struct VarTable* self, const NodeIdx name_idx,
    const int def, const uint32_t base);

// var_access.c
// 変数の表の中の位置。なければ -1
int find_var(const struct VarTable* self, const NodeIdx name_idx);
int get_var_def_idx(const struct VarTable* self, const NodeIdx name_idx);