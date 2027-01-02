/*
*  x64の命令のエンコード
*  GNU asと同じ長さの形式を選ぶ(jmp, jccだけは常にrel32)
*/

#include "encode.h"
#include "../asmgen_common.h"

#define RSP 4
#define RBP 5

// 1命令を組み立てるバッファ
struct Insn {
    uint8_t b[16];
    int len;
    int has_rip_disp;
    int rip_disp_pos;
    int32_t rip_target;
};

static void put8(struct Insn* in, const uint8_t v) {
    in->b[in->len++] = v;
}

static void put_le(struct Insn* in, uint64_t v, const int bytes) {
    for (int i = 0; i < bytes; i++) {
        put8(in, (uint8_t)(v & 0xff));
        v >>= 8;
    }
}

static int flush(struct AsmGen *restrict self, const struct Insn *restrict in) {
    const size_t start = self->asm_code_len;
    if (start > UINT32_MAX || (size_t)in->len > UINT32_MAX - start ||
        push_asmcode_to_heap(self, (const char*)in->b, (size_t)in->len) < 0) {
        return -1;
    }
    if (in->has_rip_disp) {
        return push_static_fixup(self, (struct StaticFixup){
            .disp_pos = (uint32_t)(start + (size_t)in->rip_disp_pos),
            .next_pos = (uint32_t)(start + (size_t)in->len),
            .target_off = (uint32_t)in->rip_target,
        });
    }
    return 0;
}

static int fits8(const int64_t v) {
    return v >= INT8_MIN && v <= INT8_MAX;
}

static int fits32(const int64_t v) {
    return v >= INT32_MIN && v <= INT32_MAX;
}

struct X64Opnd x64_reg(const int reg, const int size) {
    return (struct X64Opnd){.kind = XO_Reg, .reg = reg, .size = size};
}

struct X64Opnd x64_mem(const int base, const int32_t disp) {
    return (struct X64Opnd){.kind = XO_Mem, .reg = base, .disp = disp};
}

struct X64Opnd x64_rip_mem(const int32_t target_off) {
    return x64_mem(X64_RIP, target_off);
}

struct X64Opnd x64_imm(const int64_t imm) {
    return (struct X64Opnd){.kind = XO_Imm, .imm = imm};
}

// spl, bpl, sil, dil はREXがないと ah, ch, dh, bh になる
static int needs_rex_for_byte(const int reg) {
    return reg >= 4 && reg < 8;
}

// REXプレフィックス、オペコード、ModRMを出力する
// `ext`はModRMのregの欄(レジスタか、オペコードの拡張)
static void put_modrm(struct Insn *restrict in, const int size, const uint8_t *restrict op, const int op_len,
    const int ext, const int ext_is_reg, const struct X64Opnd rm) {
    const int is_rip = rm.kind == XO_Mem && rm.reg == X64_RIP;
    uint8_t rex = 0x40;
    // 16bitのプレフィックスはREXより前に置く
    if (size == 2) put8(in, 0x66);
    if (size == 8) rex |= 8;
    if (ext >= 8) rex |= 4;
    if (rm.reg >= 8 && !is_rip) rex |= 1;
    const int byte_rex = size == 1 &&
        ((ext_is_reg && needs_rex_for_byte(ext)) ||
         (rm.kind == XO_Reg && needs_rex_for_byte(rm.reg)));
    if (rex != 0x40 || byte_rex) {
        put8(in, rex);
    }
    for (int i = 0; i < op_len; i++) {
        put8(in, op[i]);
    }

    const int r = (ext & 7) << 3;
    const int base = is_rip ? 5 : rm.reg & 7;
    if (rm.kind == XO_Reg) {
        put8(in, (uint8_t)(0xC0 | r | base));
        return;
    }
    if (is_rip) {
        put8(in, (uint8_t)(r | base));
        in->has_rip_disp = 1;
        in->rip_disp_pos = in->len;
        in->rip_target = rm.disp;
        put_le(in, 0, 4);
        return;
    }
    // rbp, r13 はオフセット0でも disp8 が必要
    const int mod = rm.disp == 0 && base != RBP ? 0 : fits8(rm.disp) ? 1 : 2;
    put8(in, (uint8_t)((mod << 6) | r | base));
    // rsp, r12 がベースならSIBが必要
    if (base == RSP) {
        put8(in, 0x24);
    }
    if (mod == 1) {
        put_le(in, (uint32_t)rm.disp, 1);
    } else if (mod == 2) {
        put_le(in, (uint32_t)rm.disp, 4);
    }
}

static void put_op1(struct Insn* in, const int size, const uint8_t op,
    const int ext, const int ext_is_reg, const struct X64Opnd rm) {
    put_modrm(in, size, &op, 1, ext, ext_is_reg, rm);
}

// レジスタ番号をオペコードに含める形式
static void put_plus_reg(struct Insn* in, const int size, const uint8_t op, const int reg) {
    uint8_t rex = 0x40;
    if (size == 2) put8(in, 0x66);
    if (size == 8) rex |= 8;
    if (reg >= 8) rex |= 1;
    if (rex != 0x40 || (size == 1 && needs_rex_for_byte(reg))) {
        put8(in, rex);
    }
    put8(in, (uint8_t)(op + (reg & 7)));
}

static int bad_operand(const char* name) {
    LOG_ERR("%s: 使えないオペランドの組み合わせです", name);
    return -1;
}

int x64_mov(struct AsmGen* self, const int size, const struct X64Opnd src, const struct X64Opnd dst) {
    struct Insn in = {0};
    // レジスタの幅と命令の幅が違うのは、asでもエラーになる
    if ((src.kind == XO_Reg && src.size != size) || (dst.kind == XO_Reg && dst.size != size) ||
        dst.kind == XO_Imm || (src.kind == XO_Mem && dst.kind == XO_Mem)) {
        return bad_operand("mov");
    }

    if (src.kind == XO_Reg) {
        put_op1(&in, size, size == 1 ? 0x88 : 0x89, src.reg, 1, dst);
    } else if (src.kind == XO_Mem) {
        put_op1(&in, size, size == 1 ? 0x8A : 0x8B, dst.reg, 1, src);
    } else if (dst.kind == XO_Reg) {
        if (size == 1) {
            put_plus_reg(&in, 1, 0xB0, dst.reg);
            put_le(&in, (uint64_t)src.imm, 1);
        } else if (size == 2 || size == 4) {
            put_plus_reg(&in, size, 0xB8, dst.reg);
            put_le(&in, (uint64_t)src.imm, size);
        } else if (fits32(src.imm)) {
            put_op1(&in, 8, 0xC7, 0, 0, dst);
            put_le(&in, (uint64_t)src.imm, 4);
        } else {
            // movabs
            put_plus_reg(&in, 8, 0xB8, dst.reg);
            put_le(&in, (uint64_t)src.imm, 8);
        }
    } else {
        if (size == 8 && !fits32(src.imm)) {
            return bad_operand("mov imm64 -> mem");
        }
        put_op1(&in, size, size == 1 ? 0xC6 : 0xC7, 0, 0, dst);
        put_le(&in, (uint64_t)src.imm, size == 8 ? 4 : size);
    }
    return flush(self, &in);
}

int x64_movsx64(struct AsmGen* self, const int src_size, const struct X64Opnd src, const int dst) {
    struct Insn in = {0};
    if (src.kind == XO_Imm || (src.kind == XO_Reg && src.size != src_size)) {
        return bad_operand("movsx");
    }
    if (src_size == 1) {
        static const uint8_t movsbq[] = {0x0F, 0xBE};
        put_modrm(&in, 8, movsbq, 2, dst, 1, src);
    } else if (src_size == 2) {
        static const uint8_t movswq[] = {0x0F, 0xBF};
        put_modrm(&in, 8, movswq, 2, dst, 1, src);
    } else {
        put_op1(&in, 8, 0x63, dst, 1, src);
    }
    return flush(self, &in);
}

int x64_movzx16(struct AsmGen* self, const struct X64Opnd src, const int dst) {
    struct Insn in = {0};
    if (src.kind == XO_Imm || (src.kind == XO_Reg && src.size != 2)) {
        return bad_operand("movzx");
    }
    static const uint8_t movzwq[] = {0x0F, 0xB7};
    put_modrm(&in, 8, movzwq, 2, dst, 1, src);
    return flush(self, &in);
}

int x64_alu(struct AsmGen* self, const enum X64Alu op, const int size,
    const struct X64Opnd src, const struct X64Opnd dst) {
    struct Insn in = {0};
    if ((src.kind == XO_Reg && src.size != size) || (dst.kind == XO_Reg && dst.size != size) ||
        dst.kind == XO_Imm || (src.kind == XO_Mem && dst.kind == XO_Mem) ||
        (src.kind == XO_Imm && !fits32(src.imm))) {
        return bad_operand("alu");
    }

    if (op == XA_Imul) {
        if (dst.kind != XO_Reg || size == 1) {
            return bad_operand("imul");
        }
        if (src.kind == XO_Imm) {
            const int short_imm = fits8(src.imm);
            put_op1(&in, size, short_imm ? 0x6B : 0x69, dst.reg, 1, dst);
            put_le(&in, (uint64_t)src.imm, short_imm ? 1 : size == 2 ? 2 : 4);
        } else {
            static const uint8_t imul[] = {0x0F, 0xAF};
            put_modrm(&in, size, imul, 2, dst.reg, 1, src);
        }
        return flush(self, &in);
    }

    // `ext`は即値の形式のときのModRMの拡張、`base`はレジスタの形式のオペコード
    static const int alu_ext[] = {
        [XA_Add] = 0, [XA_Sub] = 5, [XA_Cmp] = 7, [XA_And] = 4, [XA_Or] = 1, [XA_Xor] = 6,
    };
    const int ext = alu_ext[op];
    const uint8_t base = (uint8_t)(ext * 8);
    if (src.kind == XO_Imm) {
        const int is_acc = dst.kind == XO_Reg && dst.reg == 0;
        if (size == 1) {
            if (is_acc) {
                put8(&in, (uint8_t)(base + 4));
            } else {
                put_op1(&in, 1, 0x80, ext, 0, dst);
            }
            put_le(&in, (uint64_t)src.imm, 1);
        } else if (fits8(src.imm)) {
            put_op1(&in, size, 0x83, ext, 0, dst);
            put_le(&in, (uint64_t)src.imm, 1);
        } else {
            if (is_acc) {
                if (size == 2) put8(&in, 0x66);
                if (size == 8) put8(&in, 0x48);
                put8(&in, (uint8_t)(base + 5));
            } else {
                put_op1(&in, size, 0x81, ext, 0, dst);
            }
            put_le(&in, (uint64_t)src.imm, size == 2 ? 2 : 4);
        }
    } else if (src.kind == XO_Reg) {
        put_op1(&in, size, (uint8_t)(base + (size == 1 ? 0 : 1)), src.reg, 1, dst);
    } else {
        put_op1(&in, size, (uint8_t)(base + (size == 1 ? 2 : 3)), dst.reg, 1, src);
    }
    return flush(self, &in);
}

int x64_idiv(struct AsmGen* self, const int size, const int reg) {
    struct Insn in = {0};
    put_op1(&in, size, 0xF7, 7, 0, x64_reg(reg, size));
    return flush(self, &in);
}

int x64_unary(struct AsmGen* self, const enum X64Unary op, const int size, const struct X64Opnd rm) {
    struct Insn in = {0};
    if (rm.kind == XO_Imm || (rm.kind == XO_Reg && rm.size != size)) {
        return bad_operand("unary");
    }
    put_op1(&in, size, size == 1 ? 0xF6 : 0xF7, (int)op, 0, rm);
    return flush(self, &in);
}

int x64_test(struct AsmGen* self, const int size, const struct X64Opnd src, const struct X64Opnd dst) {
    struct Insn in = {0};
    if ((src.kind == XO_Reg && src.size != size) || (dst.kind == XO_Reg && dst.size != size) ||
        dst.kind == XO_Imm || (src.kind == XO_Mem && dst.kind == XO_Mem) ||
        (src.kind == XO_Imm && !fits32(src.imm))) {
        return bad_operand("test");
    }
    if (src.kind == XO_Imm) {
        // testには符号拡張される8bit即値の形式がない
        if (dst.kind == XO_Reg && dst.reg == 0) {
            if (size == 2) put8(&in, 0x66);
            if (size == 8) put8(&in, 0x48);
            put8(&in, size == 1 ? 0xA8 : 0xA9);
        } else {
            put_op1(&in, size, size == 1 ? 0xF6 : 0xF7, 0, 0, dst);
        }
        put_le(&in, (uint64_t)src.imm, size == 8 ? 4 : size);
    } else if (src.kind == XO_Reg) {
        put_op1(&in, size, size == 1 ? 0x84 : 0x85, src.reg, 1, dst);
    } else {
        // testは左右を入れ替えても同じ
        put_op1(&in, size, size == 1 ? 0x84 : 0x85, dst.reg, 1, src);
    }
    return flush(self, &in);
}

static int shift(struct AsmGen* self, const uint8_t opcode, const enum X64Shift op, const int size,
    const struct X64Opnd rm, const int count) {
    struct Insn in = {0};
    if (rm.kind == XO_Imm || (rm.kind == XO_Reg && rm.size != size)) {
        return bad_operand("shift");
    }
    // バイトの命令はオペコードが1つ小さい
    put_op1(&in, size, (uint8_t)(size == 1 ? opcode - 1 : opcode), (int)op, 0, rm);
    if (opcode == 0xC1) {
        put8(&in, (uint8_t)count);
    }
    return flush(self, &in);
}

int x64_shift_imm(struct AsmGen* self, const enum X64Shift op, const int size, const int count,
    const struct X64Opnd rm) {
    // 1ビットは専用の短い形式
    return shift(self, count == 1 ? 0xD1 : 0xC1, op, size, rm, count);
}

int x64_shift_cl(struct AsmGen* self, const enum X64Shift op, const int size, const struct X64Opnd rm) {
    return shift(self, 0xD3, op, size, rm, 0);
}

int x64_setcc(struct AsmGen* self, const enum X64Cond cond, const int reg) {
    struct Insn in = {0};
    const uint8_t op[] = {0x0F, (uint8_t)(0x90 + cond)};
    put_modrm(&in, 1, op, 2, 0, 0, x64_reg(reg, 1));
    return flush(self, &in);
}

int x64_movzx8(struct AsmGen* self, const int src, const int dst) {
    struct Insn in = {0};
    static const uint8_t movzbl[] = {0x0F, 0xB6};
    // 命令は32bitなので、sil などに必要なREXはここで付ける
    if (needs_rex_for_byte(src) && dst < 8) {
        put8(&in, 0x40);
    }
    put_modrm(&in, 4, movzbl, 2, dst, 1, x64_reg(src, 1));
    return flush(self, &in);
}

int x64_sign_extend_rax(struct AsmGen* self, const int size) {
    struct Insn in = {0};
    if (size == 2) put8(&in, 0x66);
    if (size == 8) put8(&in, 0x48);
    put8(&in, 0x99);
    return flush(self, &in);
}

int x64_push(struct AsmGen* self, const struct X64Opnd src) {
    struct Insn in = {0};
    if (src.kind == XO_Reg) {
        // pushは常に64bit
        put_plus_reg(&in, 4, 0x50, src.reg);
    } else if (src.kind == XO_Mem) {
        put_op1(&in, 4, 0xFF, 6, 0, src);
    } else if (fits8(src.imm)) {
        put8(&in, 0x6A);
        put_le(&in, (uint64_t)src.imm, 1);
    } else if (fits32(src.imm)) {
        put8(&in, 0x68);
        put_le(&in, (uint64_t)src.imm, 4);
    } else {
        // 64bitの即値は直接積めないので、raxを経由して入れ替える
        if (x64_push(self, x64_reg(0, 8)) == -1 ||
            x64_mov(self, 8, src, x64_reg(0, 8)) == -1) {
            return -1;
        }
        // xchg %rax, (%rsp)
        put_op1(&in, 8, 0x87, 0, 1, x64_mem(RSP, 0));
    }
    return flush(self, &in);
}

int x64_pop(struct AsmGen* self, const int reg) {
    struct Insn in = {0};
    put_plus_reg(&in, 4, 0x58, reg);
    return flush(self, &in);
}

int x64_lea(struct AsmGen* self, const struct X64Opnd src, const int dst) {
    struct Insn in = {0};
    put_op1(&in, 8, 0x8D, dst, 1, src);
    return flush(self, &in);
}

int x64_sub_at_rsp(struct AsmGen* self, const int32_t imm) {
    return x64_alu(self, XA_Sub, 8, x64_imm(imm), x64_mem(RSP, 0));
}

static int one_byte(struct AsmGen* self, const uint8_t op) {
    struct Insn in = {0};
    put8(&in, op);
    return flush(self, &in);
}

int x64_leave(struct AsmGen* self) {
    return one_byte(self, 0xC9);
}

int x64_ret(struct AsmGen* self) {
    return one_byte(self, 0xC3);
}

int x64_syscall(struct AsmGen* self) {
    struct Insn in = {0};
    put8(&in, 0x0F);
    put8(&in, 0x05);
    return flush(self, &in);
}

// オペコードの後ろに、仮の4バイトのオフセットを置く
static int branch(struct AsmGen *restrict self, struct Insn in, uint32_t *restrict pos) {
    *pos = (uint32_t)(self->asm_code_len + (size_t)in.len);
    put_le(&in, 0, 4);
    return flush(self, &in);
}

int x64_jmp(struct AsmGen *restrict self, uint32_t *restrict pos) {
    struct Insn in = {0};
    put8(&in, 0xE9);
    return branch(self, in, pos);
}

int x64_jcc(struct AsmGen *restrict self, const enum X64Cond cond, uint32_t *restrict pos) {
    struct Insn in = {0};
    put8(&in, 0x0F);
    put8(&in, (uint8_t)(0x80 + cond));
    return branch(self, in, pos);
}

int x64_je(struct AsmGen *restrict self, uint32_t *restrict pos) {
    return x64_jcc(self, XC_E, pos);
}

int x64_call(struct AsmGen *restrict self, uint32_t *restrict pos) {
    struct Insn in = {0};
    put8(&in, 0xE8);
    return branch(self, in, pos);
}

void x64_patch_rel32(struct AsmGen* self, const uint32_t pos, const uint32_t target) {
    // 相対位置は次の命令の先頭から数える
    uint32_t rel = target - (pos + 4);
    for (int i = 0; i < 4; i++) {
        self->asm_code[pos + i] = (char)(rel & 0xff);
        rel >>= 8;
    }
}
