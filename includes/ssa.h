#pragma once

#include "common.h"


enum InstructionKind {
    IRK_Add,
    IRK_Sub,
    IRK_Mul,
    IRK_Div,
    IRK_Mov,
};


struct Instructions {
    enum InstructionKind* kinds;
    NodeIdx* val_idx;
    NodeIdx* left_idx;
    NodeIdx* right_idx;

    uint32_t ir_len;
    uint32_t ir_cap;
};