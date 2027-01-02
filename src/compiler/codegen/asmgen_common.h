#pragma once

/*
* asmgen/.のみで使う関数などにアクセスする
*/

#include "reg_alloc/reg_alloc.h"
#include "assemble/assemble.h"
#include "x64/x64.h"


// assemble/emit_asmcode.c
int assemble_struct_code(struct AsmGen* self, const struct Instructions* ir, const NodeIdx idx);

// fmt.c
enum OpSize convert_irtype_to_opsize(const enum InstructionType s);
char convert_irtype_to_suffix(const enum InstructionType s);

int fmt_attach_size_to_mnemo(enum InstructionKind mnemo, const enum InstructionType s);
const char* get_fmt_attach_size_to_mnemo(enum InstructionKind mnemo, const enum InstructionType s);
void fmt_label_asmcode(const NodeIdx name_idx);
void fmt_numliteral_val(const NodeIdx idx);
void fmt_register(const int reg_txt);


// search_node.c
enum OperandKind search_node_is_val(
    const struct Instructions*restrict ir,
    const NodeIdx idx,
    NodeIdx*restrict instruction_idx
);

// assemble/emit_asmcode.c
int stack_offset(const struct Instructions* ir, const NodeIdx mem_idx);
int find_stack_def(const struct Instructions* ir, const NodeIdx val);
int find_static_def(const struct Instructions* ir, const NodeIdx val);
enum InstructionType value_type(const struct Instructions* ir, const NodeIdx val);

// convert_asm.c
int asm_operand_move(const struct Instructions* ir, const uint32_t operand,
    const int store, char* out, const size_t cap);
char* asm_expand_line(const struct Instructions* ir, const uint32_t idx);

// assemble/emit_bytecode.c
int assemble_start_bytecode(struct AsmGen* self);
int assemble_label_bytecode(struct AsmGen*restrict self, const struct Instructions*restrict ir, const NodeIdx idx);
int assemble_bytecode(struct AsmGen*restrict self, const struct Instructions*restrict ir, const NodeIdx idx);
int link_bytecode(struct AsmGen*restrict self, const struct Instructions*restrict ir);

// asmgen.c
int add_func_idx_info(struct AsmGen* self, const NodeIdx func_idx);

int push_hdr_byte_code(struct AsmGen*restrict, const char*restrict, StrLen len);

int push_static_fixup(struct AsmGen* self, struct StaticFixup fixup);

int push_asmcode_to_heap(struct AsmGen*restrict self, const char*restrict push_code, StrLen len);
int append_buf_format(const char* format, ...);
void save_buf_len(void);
// save_buf_len後に追記された文字列を複製して返す。戻り値は呼び出し側でfreeする。
char* copy_buf_since_saved_len(void);
// 文字列をスタックに移す、スタックから溢れたら、ヒープにコピーする
int push_asmcode_to_stack(struct AsmGen* self);
void push_space_for_buf();
