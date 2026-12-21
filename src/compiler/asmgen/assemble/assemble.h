#pragma once


#include "asmgen.h"
#include "common.h"
#include "ssa.h"


void assemble_mov_asmcode(const struct Instructions* ir, const NodeIdx idx);
void assemble_calcul_asmcode(const struct Instructions* ir, const NodeIdx idx);