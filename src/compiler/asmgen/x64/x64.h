#pragma once

#include "asmgen.h"

static const char* const x64_register_map[DQ + 1][8] = {
    {"al", "cl", "dl", "bl", "spl", "bpl", "sil", "dil"},
    {"ax", "cx", "dx", "bx", "sp", "bp", "si", "di"},
    {"eax", "ecx", "edx", "ebx", "esp", "ebp", "esi", "edi"},
    {"rax", "rcx", "rdx", "rbx", "rsp", "rbp", "rsi", "rdi"},
};

// ssa.hの`InstructionKind`と一致する必要がある
static const char* const x64_mnemonic_map[] = {
    "add", "sub", "mul", "div", "mov", "ret"
};

const char* get_x64_register_txt(NodeIdx reg_number, enum OpSize size);
const char* get_x64_mnemonic_txt(enum InstructionKind mnemo);