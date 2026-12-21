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

enum OperandKind {
    OK_ConstNum,
    OK_Idx,
};

typedef const size_t StrLen;

extern char buf[BUF_SIZE];
extern int buf_len;


// search_node.c
enum OperandKind search_node_is_val(const struct Instructions* ir, const NodeIdx idx);

// asmgen.c
int init_asmgen(struct AsmGen* asmgen, enum EmitAsmKind kind);
void del_asmgen(struct AsmGen* asmgen);
int push_asmcode_to_heap(struct AsmGen* self, const char* push_code, StrLen len);
int append_buf_format(const char* format, ...);
void save_buf_len(void);
// save_buf_len後に追記された文字列を複製して返す。戻り値は呼び出し側でfreeする。
char* copy_buf_since_saved_len(void);
// 文字列をスタックに移す、スタックから溢れたら、ヒープにコピーする
int push_asmcode_to_stack(struct AsmGen* self);
void push_space_for_buf();
void push_comma_for_buf();
void push_line_for_buf();

// convert_asm.c
int convert_ssa_to_asmcode(struct AsmGen* self,const struct Instructions* ir);

// fmt.c
enum OpSize convert_irtype_to_opsize(const enum InstructionType s);
char convert_irtype_to_suffix(const enum InstructionType s);

void fmt_attach_size_to_mnemo(enum InstructionKind mnemo, const enum InstructionType s);
const char* get_fmt_attach_size_to_mnemo(enum InstructionKind mnemo, const enum InstructionType s);
void fmt_label_asmcode(const NodeIdx name_idx);
void fmt_numliteral_val(const NodeIdx idx);
void fmt_register(const int reg_txt);

// reg_alloc/reg_reserv.c
int bind_reg_to_val_idx(NodeIdx val_idx);
int find_reg_idx_by_val_idx(NodeIdx val_idx);

// x64/get_x64_fmt.c
const char* get_x64_mnemonic_txt(enum InstructionKind mnemo);
const char* get_x64_calcul_fmt();
const char* get_x64_register_txt(NodeIdx reg_number, enum OpSize size);
const char* get_x64_mov_fmt();