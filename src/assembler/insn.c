/*
*  ニーモニックとオペランドから、codegenのエンコーダを呼ぶ
*/

#include <string.h>

#include "as.h"


enum Form {
    F_Mov,
    F_Alu,      /* arg: enum X64Alu */
    F_Test,
    F_Unary,    /* arg: enum X64Unary */
    F_Imul,     /* 1オペランドと2オペランドの両方がある */
    F_Lea,
    F_Push,
    F_Pop,
    F_Shift,    /* arg: enum X64Shift */
    /* ここまではサイズの接尾辞をつけられる */
    F_Movsx,    /* arg: 元のサイズ */
    F_Movzbl,
    F_Movzwq,
    F_Setcc,    /* arg: enum X64Cond */
    F_Movabs,
    F_SignExt,  /* arg: サイズ */
    F_Jmp,
    F_Jcc,      /* arg: enum X64Cond */
    F_Call,
    F_Leave,
    F_Ret,
    F_Syscall,
    F_Nop,
};

struct Mnemonic {
    const char* name;
    enum Form form;
    int arg;
};

// IRの命令にあるものは、codegenのニーモニック表を使う
#define IR_NAME(kind) x64_mnemonic_map[kind]

static int find_mnemonic(const char* name, struct Mnemonic* out) {
    const struct Mnemonic table[] = {
        {IR_NAME(IRK_Mov), F_Mov, 0},
        {IR_NAME(IRK_Add), F_Alu, XA_Add},
        {IR_NAME(IRK_Sub), F_Alu, XA_Sub},
        {IR_NAME(IRK_Mul), F_Imul, 0},
        {IR_NAME(IRK_Div), F_Unary, XU_Div},
        {IR_NAME(IRK_Ret), F_Ret, 0},
        {"cmp", F_Alu, XA_Cmp}, {"and", F_Alu, XA_And}, {"or", F_Alu, XA_Or}, {"xor", F_Alu, XA_Xor},
        {"test", F_Test, 0},
        {"not", F_Unary, XU_Not}, {"neg", F_Unary, XU_Neg}, {"mul", F_Unary, XU_Mul},
        {"idiv", F_Unary, XU_Idiv},
        {"lea", F_Lea, 0}, {"push", F_Push, 0}, {"pop", F_Pop, 0},
        {"movsbq", F_Movsx, 1}, {"movslq", F_Movsx, 4}, {"movswq", F_Movsx, 2},
        {"movzwq", F_Movzwq, 0},
        {"movabsq", F_Movabs, 0},
        {"movzbl", F_Movzbl, 0},
        {"sal", F_Shift, XS_Shl}, {"shl", F_Shift, XS_Shl}, {"shr", F_Shift, XS_Shr}, {"sar", F_Shift, XS_Sar},
        {"sete", F_Setcc, XC_E}, {"setz", F_Setcc, XC_E}, {"setne", F_Setcc, XC_NE}, {"setnz", F_Setcc, XC_NE},
        {"setl", F_Setcc, XC_L}, {"setge", F_Setcc, XC_GE}, {"setle", F_Setcc, XC_LE}, {"setg", F_Setcc, XC_G},
        {"setb", F_Setcc, XC_B}, {"setae", F_Setcc, XC_AE}, {"setbe", F_Setcc, XC_BE}, {"seta", F_Setcc, XC_A},
        {"cqo", F_SignExt, 8}, {"cqto", F_SignExt, 8}, {"cdq", F_SignExt, 4}, {"cltd", F_SignExt, 4},
        {"cwd", F_SignExt, 2}, {"cwtd", F_SignExt, 2},
        {"jmp", F_Jmp, 0}, {"call", F_Call, 0}, {"callq", F_Call, 0},
        {"leave", F_Leave, 0}, {"leaveq", F_Leave, 0}, {"retq", F_Ret, 0},
        {"syscall", F_Syscall, 0}, {"nop", F_Nop, 0},
        {"jo", F_Jcc, XC_O}, {"jno", F_Jcc, XC_NO},
        {"jb", F_Jcc, XC_B}, {"jc", F_Jcc, XC_B}, {"jnae", F_Jcc, XC_B},
        {"jae", F_Jcc, XC_AE}, {"jnb", F_Jcc, XC_AE}, {"jnc", F_Jcc, XC_AE},
        {"je", F_Jcc, XC_E}, {"jz", F_Jcc, XC_E}, {"jne", F_Jcc, XC_NE}, {"jnz", F_Jcc, XC_NE},
        {"jbe", F_Jcc, XC_BE}, {"jna", F_Jcc, XC_BE}, {"ja", F_Jcc, XC_A}, {"jnbe", F_Jcc, XC_A},
        {"js", F_Jcc, XC_S}, {"jns", F_Jcc, XC_NS},
        {"jp", F_Jcc, XC_P}, {"jpe", F_Jcc, XC_P}, {"jnp", F_Jcc, XC_NP}, {"jpo", F_Jcc, XC_NP},
        {"jl", F_Jcc, XC_L}, {"jnge", F_Jcc, XC_L}, {"jge", F_Jcc, XC_GE}, {"jnl", F_Jcc, XC_GE},
        {"jle", F_Jcc, XC_LE}, {"jng", F_Jcc, XC_LE}, {"jg", F_Jcc, XC_G}, {"jnle", F_Jcc, XC_G},
    };
    for (size_t i = 0; i < sizeof(table) / sizeof(table[0]); i++) {
        if (strcmp(table[i].name, name) == 0) {
            *out = table[i];
            return 1;
        }
    }
    return 0;
}

// `addl`のような名前を、命令とサイズに分ける。接尾辞がなければサイズは0
static int split_mnemonic(const char* name, struct Mnemonic* out, int* size) {
    *size = 0;
    if (find_mnemonic(name, out)) {
        return 1;
    }
    const size_t len = strlen(name);
    char base[16];
    if (len < 2 || len > sizeof(base)) {
        return 0;
    }
    // 接尾辞はIRの型に対応する
    enum InstructionType ty;
    switch (name[len - 1]) {
        case 'b': ty = IRT_I8; break;
        case 'w': ty = IRT_I16; break;
        case 'l': ty = IRT_I32; break;
        case 'q': ty = IRT_I64; break;
        default: return 0;
    }
    *size = ty == IRT_I8 ? 1 : ty == IRT_I16 ? 2 : ty == IRT_I32 ? 4 : 8;
    memcpy(base, name, len - 1);
    base[len - 1] = '\0';
    return find_mnemonic(base, out) && out->form < F_Movsx;
}

// 即値が`size`バイトの命令で使える範囲か調べて、エンコーダに渡す値にする
static int fix_imm(const struct Assembler* as, struct X64Opnd* opnd, const int size, const int line) {
    const int64_t v = opnd->imm;
    if (size == 1 && v >= INT8_MIN && v <= UINT8_MAX) {
        opnd->imm = (int8_t)(uint8_t)v;
    } else if (size == 2 && v >= INT16_MIN && v <= UINT16_MAX) {
        opnd->imm = (int16_t)(uint16_t)v;
    } else if (size == 4 && v >= INT32_MIN && v <= UINT32_MAX) {
        opnd->imm = (int32_t)(uint32_t)v;
    } else if (size != 8) {
        return as_error(as, line, "即値が大きすぎます");
    }
    return 0;
}

static int branch(struct Assembler* as, const struct Mnemonic* m, const struct AsOpnd* target, const int line) {
    if (target->kind != AO_Sym) {
        return as_error(as, line, "飛び先はラベルだけです(間接ジャンプは未対応)");
    }
    const int sym = as_symbol(as, target->sym);
    if (sym == -1) {
        return -1;
    }
    struct Fixup fixup = {0};
    int r;
    if (m->form == F_Call) {
        fixup.kind = FX_Call;
        fixup.name = (NodeIdx)sym;
        r = x64_call(&as->gen, &fixup.pos);
    } else {
        fixup.kind = FX_Jmp;
        fixup.id = (NodeIdx)sym;
        r = m->form == F_Jmp ? x64_jmp(&as->gen, &fixup.pos)
                             : x64_jcc(&as->gen, (enum X64Cond)m->arg, &fixup.pos);
    }
    return r == -1 ? -1 : as_push_fixup(as, fixup);
}

static int operand_count_ok(const enum Form form, const int n) {
    switch (form) {
        case F_Mov: case F_Alu: case F_Test: case F_Lea: case F_Movsx: case F_Movabs:
        case F_Movzbl: case F_Movzwq: case F_Shift:
            return n == 2;
        case F_Unary: case F_Imul:
            return n == 1 || n == 2;
        case F_Push: case F_Pop: case F_Setcc: case F_Jmp: case F_Jcc: case F_Call:
            return n == 1;
        default:
            return n == 0;
    }
}

static int encode(struct Assembler* as, const struct Mnemonic* m, int size,
    const struct AsOpnd* opnds, const int n, const int line) {
    struct AsmGen* gen = &as->gen;
    switch (m->form) {
        case F_Jmp: case F_Jcc: case F_Call:
            return branch(as, m, &opnds[0], line);
        case F_Leave: return x64_leave(gen);
        case F_Ret: return x64_ret(gen);
        case F_Syscall: return x64_syscall(gen);
        case F_Nop: return push_asmcode_to_heap(gen, "\x90", 1);
        case F_SignExt: return x64_sign_extend_rax(gen, m->arg);
        default: break;
    }

    struct X64Opnd src = opnds[0].x64;
    struct X64Opnd dst = opnds[n - 1].x64;
    for (int i = 0; i < n; i++) {
        if (opnds[i].kind == AO_Sym) {
            return as_error(as, line, "シンボルを使ったメモリ参照は未対応です");
        }
    }

    switch (m->form) {
        case F_Push:
            if ((size != 0 && size != 8) || (src.kind == XO_Reg && src.size != 8) ||
                (src.kind == XO_Imm && (src.imm < INT32_MIN || src.imm > INT32_MAX))) {
                break;
            }
            return x64_push(gen, src);
        case F_Pop:
            if ((size != 0 && size != 8) || src.kind != XO_Reg || src.size != 8) {
                break;
            }
            return x64_pop(gen, src.reg);
        case F_Lea:
            if ((size != 0 && size != 8) || src.kind != XO_Mem || dst.kind != XO_Reg || dst.size != 8) {
                break;
            }
            return x64_lea(gen, src, dst.reg);
        case F_Movsx:
            if (dst.kind != XO_Reg || dst.size != 8) {
                break;
            }
            return x64_movsx64(gen, m->arg, src, dst.reg);
        case F_Movzbl:
            if (src.kind != XO_Reg || src.size != 1 || dst.kind != XO_Reg || dst.size != 4) {
                break;
            }
            return x64_movzx8(gen, src.reg, dst.reg);
        case F_Movzwq:
            if (dst.kind != XO_Reg || dst.size != 8) {
                break;
            }
            return x64_movzx16(gen, src, dst.reg);
        case F_Setcc:
            if (src.kind != XO_Reg || src.size != 1) {
                break;
            }
            return x64_setcc(gen, (enum X64Cond)m->arg, src.reg);
        case F_Shift:
            // 幅は接尾辞か、ずらされるレジスタで決まる
            if (size == 0 && dst.kind == XO_Reg) {
                size = dst.size;
            }
            if (size == 0) {
                break;
            }
            if (src.kind == XO_Imm && src.imm >= 0 && src.imm <= UINT8_MAX) {
                return x64_shift_imm(gen, (enum X64Shift)m->arg, size, (int)src.imm, dst);
            }
            // `%cl`
            if (src.kind == XO_Reg && src.size == 1 && src.reg == 1) {
                return x64_shift_cl(gen, (enum X64Shift)m->arg, size, dst);
            }
            break;
        case F_Movabs:
            if (src.kind != XO_Imm || dst.kind != XO_Reg || dst.size != 8 ||
                (src.imm >= INT32_MIN && src.imm <= INT32_MAX)) {
                // 32bitに収まる値は、エンコーダが短い形式を選ぶので`as`と変わってしまう
                return as_error(as, line, "`movabsq`は32bitを超える即値だけ対応しています");
            }
            return x64_mov(gen, 8, src, dst);
        default:
            break;
    }
    if (m->form >= F_Push) {
        return as_error(as, line, "オペランドの組み合わせが不正です");
    }

    // 接尾辞がなければレジスタの幅から決める
    if (size == 0) {
        if (dst.kind == XO_Reg) size = dst.size;
        else if (src.kind == XO_Reg) size = src.size;
        else return as_error(as, line, "サイズが決まりません。接尾辞(b, w, l, q)をつけてください");
    }
    if (n == 2 && src.kind == XO_Imm && fix_imm(as, &src, size, line) == -1) {
        return -1;
    }

    switch (m->form) {
        case F_Mov:
            return x64_mov(gen, size, src, dst);
        case F_Alu:
            return x64_alu(gen, (enum X64Alu)m->arg, size, src, dst);
        case F_Test:
            return x64_test(gen, size, src, dst);
        case F_Imul:
            if (n == 1) {
                return x64_unary(gen, XU_Imul, size, src);
            }
            return x64_alu(gen, XA_Imul, size, src, dst);
        case F_Unary:
            if (n == 2) {
                // `div %ecx, %eax`のように、割られる側のraxを書ける
                if ((m->arg != XU_Div && m->arg != XU_Idiv) ||
                    dst.kind != XO_Reg || dst.reg != 0 || dst.size != size) {
                    break;
                }
            }
            return x64_unary(gen, (enum X64Unary)m->arg, size, src);
        default:
            break;
    }
    return as_error(as, line, "オペランドの組み合わせが不正です");
}

int as_instruction(struct Assembler* as, const char* mnemonic,
    const struct AsOpnd* opnds, int opnds_len, int line) {
    struct Mnemonic m;
    int size;
    if (!split_mnemonic(mnemonic, &m, &size)) {
        return as_error(as, line, "未対応の命令です: %s", mnemonic);
    }
    if (!operand_count_ok(m.form, opnds_len)) {
        return as_error(as, line, "オペランドの数が違います: %s", mnemonic);
    }
    const uint32_t static_fixup_start = as->gen.static_fixup_len;
    if (encode(as, &m, size, opnds, opnds_len, line) == -1) {
        return as_error(as, line, "エンコードできません: %s", mnemonic);
    }
    for (int i = 0; i < opnds_len; i++) {
        if (opnds[i].kind != AO_Mem || opnds[i].x64.reg != X64_RIP) {
            continue;
        }
        const int sym = as_symbol(as, opnds[i].sym);
        if (sym < 0 || as->gen.static_fixup_len != static_fixup_start + 1) {
            return -1;
        }
        const struct StaticFixup* fixup = &as->gen.static_fixups[static_fixup_start];
        if (as_push_reloc(as, (struct AsReloc){
                .pos = fixup->disp_pos,
                .sym = (uint32_t)sym,
                .type = AS_R_X86_64_PC32,
                // RIPは次の命令を指すので、後ろに即値があればその分も引く
                .addend = opnds[i].addend - (int)(fixup->next_pos - fixup->disp_pos)}) < 0) {
            return -1;
        }
        as->gen.static_fixup_len = static_fixup_start;
    }
    return 0;
}
