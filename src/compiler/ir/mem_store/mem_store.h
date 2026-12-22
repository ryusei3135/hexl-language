#pragma once


#include "ssa.h"
#include "ir.h"

// stack.c
int inject_stack_alloc(struct IR* self, const NodeIdx base_ty_idx, NodeIdx* out, const enum OpSize s, enum InstructionKind ir_kind);
