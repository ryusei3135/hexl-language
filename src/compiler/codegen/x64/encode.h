#pragma once

/*
*  x64の命令を機械語のバイト列にする関数
*  バイト列は`AsmGen`の`asm_code`に追加する
*/

#include "asmgen.h"

enum X64OpndKind {
    XO_Reg,
    XO_Mem,
    XO_Imm,
};

// レジスタ番号はx64の番号(`x64_register_map`の添字と同じ)
struct X64Opnd {
    enum X64OpndKind kind;
    // XO_Regならレジスタ番号、XO_Memならベースのレジスタ番号
    int reg;
    // XO_Memのオフセット
    int32_t disp;
    // XO_Immの値
    int64_t imm;
    // XO_Regのバイトサイズ
    int size;
};

enum X64Alu {
    XA_Add,
    XA_Sub,
    XA_Imul,
    XA_Cmp,
};

struct X64Opnd x64_reg(const int reg, const int size);
struct X64Opnd x64_mem(const int base, const int32_t disp);
struct X64Opnd x64_imm(const int64_t imm);

// 以下の関数は成功なら0、失敗なら-1
// `size`は1, 4, 8
int x64_mov(struct AsmGen* self, const int size, const struct X64Opnd src, const struct X64Opnd dst);
// `src_size`(1か4)の値を64bitに符号拡張して`dst`レジスタに入れる
int x64_movsx64(struct AsmGen* self, const int src_size, const struct X64Opnd src, const int dst);
// `dst = dst op src`。即値は32bitに収まること
int x64_alu(struct AsmGen* self, const enum X64Alu op, const int size,
    const struct X64Opnd src, const struct X64Opnd dst);
int x64_idiv(struct AsmGen* self, const int size, const int reg);
// cqo (size 8) か cdq (size 4)
int x64_sign_extend_rax(struct AsmGen* self, const int size);
int x64_push(struct AsmGen* self, const struct X64Opnd src);
int x64_pop(struct AsmGen* self, const int reg);
int x64_lea(struct AsmGen* self, const struct X64Opnd src, const int dst);
// `subq $imm, (%rsp)` と `subq $imm, %rsp` / `addq $imm, %rsp` は x64_alu を使う
int x64_sub_at_rsp(struct AsmGen* self, const int32_t imm);
int x64_leave(struct AsmGen* self);
int x64_ret(struct AsmGen* self);
int x64_syscall(struct AsmGen* self);
// 飛び先は後で`x64_patch_rel32`で埋める。`pos`は埋める4バイトの位置
int x64_jmp(struct AsmGen *restrict self, uint32_t *restrict pos);
int x64_je(struct AsmGen *restrict self, uint32_t *restrict pos);
int x64_call(struct AsmGen *restrict self, uint32_t *restrict pos);
void x64_patch_rel32(struct AsmGen* self, const uint32_t pos, const uint32_t target);
