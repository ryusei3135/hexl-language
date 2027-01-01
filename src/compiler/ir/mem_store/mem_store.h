#pragma once


#include "ssa.h"
#include "ir.h"

// resolve_ty.c
int resolve_ty_name(const NodeIdx ty_idx, enum InstructionType* out_ty);

// stack.c
int inject_stack_alloc(struct IR*restrict self, const NodeIdx base_ty_idx, NodeIdx*restrict out, const enum OpSize s);

// static.c
int inject_static_alloc(struct IR*restrict self, const NodeIdx base_ty_idx, NodeIdx*restrict out, const enum OpSize s);
