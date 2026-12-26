#pragma once


#include "node.h"
#include "parse.h"


// genecric_node.c
int init_struct_generic_node(struct StructDefNodes* self);
int add_struct_generic_ty(struct StructDefNodes* self, const NodeIdx node_idx);
// 名前が一致するジェネリックのノードのidx。なければ -1
int find_struct_generic_ty(const struct Parser* self, const NodeIdx struct_idx, const NodeIdx name_idx);

// struct_node.c
// 構造体の初期化関数
int init_struct_def_node(struct StructDefNodes* self);
void del_struct_def_node(struct StructDefNodes* self);
// 構造体の情報を追加する関数
void make_struct_padding(struct Parser* self, const NodeIdx struct_idx);
int add_struct_field(struct Parser* self, const NodeIdx struct_idx, const NodeIdx name, const NodeIdx ty);
int make_new_struct(struct StructDefNodes* self, const NodeIdx name_idx);
// サイズが0(ジェネリックの型)のフィールドはオフセットも0
int push_struct_field(struct StructDefNodes* self, const NodeIdx struct_idx,
    const NodeIdx name, const NodeIdx ty, const uint32_t size);
void pad_struct(struct StructDefNodes* self, const NodeIdx struct_idx);