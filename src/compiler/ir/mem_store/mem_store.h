#pragma once


#include "ssa.h"
#include "ir.h"

// stack.c
int inject_stack_alloc(struct IR* self, const NodeIdx base_ty_idx, const int alloc_len, NodeIdx* out);