#pragma once


#include "asmgen.h"
#include "common.h"
#include "ssa.h"



void release_dead_reg(const struct Instructions* ir, const NodeIdx val, const NodeIdx idx);
int assemble_calcul_asmcode(const struct Instructions* ir, const NodeIdx idx);
int assemble_one_operand_asmcode(const struct Instructions* ir, const NodeIdx idx);
int assemble_stack_var_code(const struct Instructions* ir, const NodeIdx idx);
int assemble_jmp_code(const struct Instructions* ir, const NodeIdx idx);

// emit_bytecode.c
int assemble_calcul_bytecode(struct AsmGen* self, const struct Instructions* ir, const NodeIdx idx);