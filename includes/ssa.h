#pragma once

#include "common.h"


enum InstructionKind {
    IRK_Add,
    IRK_Sub,
    IRK_Mul,
    IRK_Div,
    IRK_Mov,
    IRK_Ret,

    IRK_Label,
    // valにidx
    IRK_ConstNum,
    IRK_END_FUNC,
    IRK_Mem, 
};

enum InstructionType {
    IRT_I64,
    IRT_I32,
    IRT_U64,
    IRT_U32,
    IRT_STACK,
    IRT_FUNC,
};


struct Instructions {
    enum InstructionKind* kinds;
    enum InstructionType* types;
    NodeIdx* val_idx;
    NodeIdx* left_idx;
    NodeIdx* right_idx;

    uint32_t ir_len;
    uint32_t ir_cap;
};


int push_ssa_ir(
    struct Instructions* ssa,
    enum InstructionKind k,
    enum InstructionType t,
    const NodeIdx val,
    const NodeIdx l,
    const NodeIdx r
);