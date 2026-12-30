#pragma once

#include "asmgen.h"

static const char* const x64_register_map[DQ + 1][16] = {
    {"al", "cl", "dl", "bl", "spl", "bpl", "sil", "dil",
        "r8b", "r9b", "r10b", "r11b", "r12b", "r13b", "r14b", "r15b"},
    {"ax", "cx", "dx", "bx", "sp", "bp", "si", "di",
        "r8w", "r9w", "r10w", "r11w", "r12w", "r13w", "r14w", "r15w"},
    {"eax", "ecx", "edx", "ebx", "esp", "ebp", "esi", "edi",
        "r8d", "r9d", "r10d", "r11d", "r12d", "r13d", "r14d", "r15d"},
    {"rax", "rcx", "rdx", "rbx", "rsp", "rbp", "rsi", "rdi",
        "r8", "r9", "r10", "r11", "r12", "r13", "r14", "r15"},
};

// ssa.hの`InstructionKind`と一致する必要がある
static const char* const x64_mnemonic_map[] = {
    "add", "sub", "imul", "div", "mov", "ret"
};


static const char*const assign_stack_fmt = "mov%c %s, %d(%%rbp)\n";

// x64/get_x64_fmt.c
const char* get_x64_mnemonic_txt(enum InstructionKind mnemo);
const char* get_x64_calcul_fmt();
const char* get_x64_register_txt(NodeIdx reg_number, enum OpSize size);
const char* get_x64_mov_fmt();
const char* stack_frame_start();
const char* stack_frame_end();