#pragma once

#include "common.h"
#include "ssa.h"


enum EmitAsmKind {
    X86_64,
};

#define STACK_ASMCODE_CAP 1024

struct AsmGen {
    enum EmitAsmKind emit_kind;
    char* asm_code;
    size_t asm_code_len;
    size_t asm_code_cap;

    char stack_asmcode[STACK_ASMCODE_CAP];
    uint32_t stack_code_len;
};


enum OpSize {
    DB = 0,
    DW = 1,
    DD = 2,
    DQ = 3,
};

// asmgen.c
int init_asmgen(struct AsmGen* asmgen, enum EmitAsmKind kind);
void del_asmgen(struct AsmGen* asmgen);
int push_asmcode(struct AsmGen* self, const char* push_code, const uint32_t len);
int convert_ssa_to_asmcode(struct AsmGen* self,const struct Instructions* ir);