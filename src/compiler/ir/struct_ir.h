#pragma once

#include "ir.h"

// gen_ir.c
int gen_expr(struct IR* self, const NodeIdx ty_idx, const NodeIdx node_idx, NodeIdx* out_value);

// struct_ir.c
int gen_field_get(struct IR* self, const NodeIdx ty_idx, const NodeIdx node_idx, NodeIdx* out_value);
int gen_value_call(struct IR* self, const NodeIdx ty_idx, const NodeIdx node_idx, NodeIdx* out_value);
int gen_stmt_call(struct IR* self, const NodeIdx node_idx);
// 構造体に関する文なら処理して1、違えば0、エラーは負
int gen_struct_def(struct IR* self, const NodeIdx def_var_idx, const NodeIdx value_idx);
int gen_params(struct IR* self, const uint32_t func_idx, const NodeIdx ret_ty_idx);
