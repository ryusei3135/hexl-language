#pragma once


#include "node.h"
#include "parse.h"


// 構造体の初期化関数
int init_struct_def_node(struct StructDefNodes* self);
void del_struct_def_node(struct StructDefNodes* self);

// 構造体の情報を追加する関数
void make_struct_padding(struct Parser* self, const NodeIdx struct_idx);
int add_struct_field(struct Parser* self, const NodeIdx struct_idx, const NodeIdx name, const NodeIdx ty);
int make_new_struct(struct StructDefNodes* self, const NodeIdx name_idx);