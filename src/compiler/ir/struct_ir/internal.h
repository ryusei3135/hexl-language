#pragma once

#include "struct_ir.h"
#include "../def_tables/def_tables.h"
#include "../mem_store/mem_store.h"


void emit(struct IR* self, const enum InstructionKind k, const enum InstructionType t,
    const NodeIdx val, const NodeIdx l, const NodeIdx r);
uint32_t alloc_object(struct IR* self, const uint32_t size);
NodeIdx value_ty(const struct IR* self, NodeIdx ty_idx);
enum InstructionType scalar_ty(const struct IR* self, NodeIdx ty_idx);
const char* struct_name(const struct IR* self, const int def);
int find_field(const struct IR* self, const int def, const NodeIdx name_idx);
NodeIdx load(struct IR* self, const enum InstructionType ty, const uint32_t base, const uint32_t offset);
enum InstructionType reg_ty(const struct IR* self, const NodeIdx ty_idx);
uint32_t gen_ptr_expr(struct IR*restrict self, const NodeIdx expr, NodeIdx*restrict out_value);
void collect(const struct Nodes*restrict n, const NodeIdx idx, NodeIdx*restrict out, int*restrict len);
void read_signature(struct IR*restrict self, struct Callee*restrict c, const uint32_t func_idx, const int instance);
int has_ret(const struct IR* self, const NodeIdx scope);
void copy_struct(struct IR* self, const int def, const uint32_t src, const uint32_t dest);
int natural_ty(struct IR* self, const NodeIdx expr);
int unify_ty(const int a, const int b);
enum InstructionType operand_ty(const int ty);
NodeIdx gen_as(struct IR* self, const enum InstructionType ty, const NodeIdx expr);
NodeIdx number(struct IR* self, const enum InstructionType ty, const char* text);
NodeIdx binary(struct IR* self, const enum InstructionKind k, const enum InstructionType ty,
    const NodeIdx left, const NodeIdx right);
void check_char_literal(const struct IR* self, const NodeIdx expr);
