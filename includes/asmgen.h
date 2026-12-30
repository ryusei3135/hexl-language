#pragma once

#include "common.h"
#include "ssa.h"


enum EmitAsmKind {
    X86_64,
};

#define STACK_ASMCODE_CAP 1024
#define BUF_SIZE 128

struct AsmGen {
    enum EmitAsmKind emit_kind;
    char* asm_code;
    size_t asm_code_len;
    size_t asm_code_cap;
    char* hdr_code;
    size_t hdr_code_len;
    size_t hdr_code_cap;
    // 一回この変数に文字をスタックしあふれそうになったか、処理が終わるときに、
    // ヒープに置く
    char stack_asmcode[STACK_ASMCODE_CAP];
    uint32_t stack_code_len;
};


enum OpSize {
    DB = 0,
    DW = 1,
    DD = 2,
    DQ = 3,
};

enum OperandKind {
    OK_ConstNum,
    OK_Idx,
};

enum EmitCodeKind {
    AsmCode,
    ByteCodeElfX64
};

typedef const size_t StrLen;

extern char buf[BUF_SIZE];
extern int buf_len;


// asmgen.c
int init_asmgen(struct AsmGen* asmgen, enum EmitAsmKind kind);
void del_asmgen(struct AsmGen* asmgen);

// convert_asm.c
int convert_global_def_asmcode(struct AsmGen* self, const struct Instructions* ir);
int convert_ssa_to_asmcode(struct AsmGen* self,const struct Instructions* ir, const enum EmitCodeKind);