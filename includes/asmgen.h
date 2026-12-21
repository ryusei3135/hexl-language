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

typedef const size_t StrLen;

// `InstructKind`をニーモニックのもじれつに変換する
static char* IR_KIND_TABLE[] = {
    "add", "sub", "mul", "div", "mov", "ret"
};

static char buf[BUF_SIZE];
static int buf_len = 0;



// asmgen.c
int init_asmgen(struct AsmGen* asmgen, enum EmitAsmKind kind);
void del_asmgen(struct AsmGen* asmgen);
int push_asmcode_to_heap(struct AsmGen* self, const char* push_code, StrLen len);
// 文字列をスタックに移す、スタックから溢れたら、ヒープにコピーする
int push_asmcode_to_stack(struct AsmGen* self);
void push_space_for_buf();
void push_comma_for_buf();
void push_line_for_buf();

// convert_asm.c
int convert_ssa_to_asmcode(struct AsmGen* self,const struct Instructions* ir);

// fmt.c
StrLen fmt_attach_size_to_mnemo(enum InstructionKind mnemo, const enum InstructionType s);
StrLen fmt_label_asmcode(const NodeIdx name_idx);
StrLen fmt_numliteral_val(const NodeIdx idx);
StrLen fmt_register(const char* reg_txt);