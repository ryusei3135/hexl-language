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

#define X64_RIP 16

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
    XA_And,
    XA_Or,
    XA_Xor,
};

// F7系の1オペランド命令。値はModRMの拡張
enum X64Unary {
    XU_Not = 2,
    XU_Neg = 3,
    XU_Mul = 4,
    XU_Imul = 5,
    XU_Div = 6,
    XU_Idiv = 7,
};

// シフト命令。値はModRMの拡張
enum X64Shift {
    XS_Shl = 4,
    XS_Shr = 5,
    XS_Sar = 7,
};

// 条件ジャンプの条件。値はオペコードの下位4bit
enum X64Cond {
    XC_O, XC_NO, XC_B, XC_AE, XC_E, XC_NE, XC_BE, XC_A,
    XC_S, XC_NS, XC_P, XC_NP, XC_L, XC_GE, XC_LE, XC_G,
};

struct X64Opnd x64_reg(const int reg, const int size);
struct X64Opnd x64_mem(const int base, const int32_t disp);
struct X64Opnd x64_rip_mem(const int32_t target_off);
struct X64Opnd x64_imm(const int64_t imm);

// 以下の関数は成功なら0、失敗なら-1
// `size`は1, 2, 4, 8
int x64_mov(struct AsmGen* self, const int size, const struct X64Opnd src, const struct X64Opnd dst);
// `src_size`(1, 2, 4)の値を64bitに符号拡張して`dst`レジスタに入れる
int x64_movsx64(struct AsmGen* self, const int src_size, const struct X64Opnd src, const int dst);
// `dst = dst op src`。即値は32bitに収まること
int x64_alu(struct AsmGen* self, const enum X64Alu op, const int size,
    const struct X64Opnd src, const struct X64Opnd dst);
// 16bitの値をゼロ拡張して、64bitの`dst`に入れる
int x64_movzx16(struct AsmGen* self, const struct X64Opnd src, const int dst);
int x64_idiv(struct AsmGen* self, const int size, const int reg);
int x64_unary(struct AsmGen* self, const enum X64Unary op, const int size, const struct X64Opnd rm);
// `src`はレジスタか即値
int x64_test(struct AsmGen* self, const int size, const struct X64Opnd src, const struct X64Opnd dst);
// ビット数が即値のシフトと、clのシフト
int x64_shift_imm(struct AsmGen* self, const enum X64Shift op, const int size, const int count,
    const struct X64Opnd rm);
int x64_shift_cl(struct AsmGen* self, const enum X64Shift op, const int size, const struct X64Opnd rm);
// 条件が成り立てば1、違えば0を、レジスタの下位8bitに入れる
int x64_setcc(struct AsmGen* self, const enum X64Cond cond, const int reg);
// `src`の下位8bitをゼロ拡張して、32bitの`dst`に入れる
int x64_movzx8(struct AsmGen* self, const int src, const int dst);
// cqo (size 8), cdq (size 4), cwd (size 2)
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
int x64_jcc(struct AsmGen *restrict self, const enum X64Cond cond, uint32_t *restrict pos);
void x64_patch_rel32(struct AsmGen* self, const uint32_t pos, const uint32_t target);
