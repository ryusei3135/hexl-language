/*
*  1文を、ラベル、ディレクティブ、命令のどれかとして読む
*/

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "as.h"


// `pos`の位置から読んでいく
struct Cursor {
    struct Assembler* as;
    const struct AsStmt* st;
    int pos;
};

static int peek_is(const struct Cursor* c, const enum AsTknKind kind) {
    return c->pos < c->st->len && c->st->tkns[c->pos].kind == kind;
}

static int accept(struct Cursor* c, const enum AsTknKind kind) {
    if (!peek_is(c, kind)) {
        return 0;
    }
    c->pos++;
    return 1;
}

static const char* text(const struct Cursor* c) {
    return c->st->tkns[c->pos].text;
}

#define ERR(c, ...) as_error((c)->as, (c)->st->line, __VA_ARGS__)

// `.L0_1`や`foo.bar`のような名前を読む。名前でなければ0
static int read_name(struct Cursor* c, char out[AS_MAX_NAME]) {
    size_t len = 0;
    out[0] = '\0';
    int need_word = !peek_is(c, AT_Ident);
    if (need_word && !peek_is(c, AT_Dot)) {
        return 0;
    }
    for (;;) {
        const char* part;
        if (peek_is(c, AT_Dot)) {
            part = ".";
            need_word = 1;
        } else if (need_word && (peek_is(c, AT_Ident) || peek_is(c, AT_Num))) {
            part = text(c);
            need_word = 0;
        } else if (len == 0 && peek_is(c, AT_Ident)) {
            part = text(c);
        } else {
            break;
        }
        const size_t n = strlen(part);
        if (len + n >= AS_MAX_NAME) {
            ERR(c, "名前が長すぎます");
            return 0;
        }
        memcpy(out + len, part, n + 1);
        len += n;
        c->pos++;
    }
    return len > 0;
}

// 符号つきの整数。10進、`0x`の16進、`0`で始まる8進
static int read_int(struct Cursor* c, int64_t* out) {
    const int minus = accept(c, AT_Minus);
    if (!minus) {
        accept(c, AT_Plus);
    }
    if (!peek_is(c, AT_Num)) {
        return ERR(c, "数値が必要です(式やシンボルは未対応)");
    }
    char* end;
    errno = 0;
    uint64_t v = strtoull(text(c), &end, 0);
    if (errno != 0 || *end != '\0') {
        return ERR(c, "数値が不正です: %s", text(c));
    }
    c->pos++;
    *out = (int64_t)(minus ? 0 - v : v);
    return 0;
}

// `%`の後のレジスタ名
static int read_reg(struct Cursor* c, struct X64Opnd* out) {
    if (!accept(c, AT_Percent) || !peek_is(c, AT_Ident)) {
        return ERR(c, "レジスタが必要です");
    }
    static const int bytes[] = {[DB] = 1, [DW] = 2, [DD] = 4, [DQ] = 8};
    static const enum OpSize sizes[] = {DB, DW, DD, DQ};
    for (int s = 0; s < 4; s++) {
        for (int r = 0; r < 16; r++) {
            if (strcmp(text(c), x64_register_map[sizes[s]][r]) == 0) {
                c->pos++;
                *out = x64_reg(r, bytes[sizes[s]]);
                return 0;
            }
        }
    }
    return ERR(c, "未対応のレジスタです: %%%s", text(c));
}

static int read_operand(struct Cursor* c, struct AsOpnd* out) {
    memset(out, 0, sizeof(*out));
    if (peek_is(c, AT_Percent)) {
        out->kind = AO_Reg;
        return read_reg(c, &out->x64);
    }
    if (accept(c, AT_Dollar)) {
        int64_t v;
        if (read_int(c, &v) == -1) {
            return -1;
        }
        out->kind = AO_Imm;
        out->x64 = x64_imm(v);
        return 0;
    }
    if (read_name(c, out->sym)) {
        out->kind = AO_Sym;
        if (accept(c, AT_At)) {
            // `foo@PLT`は`foo`と同じに扱う
            if (!peek_is(c, AT_Ident) || strcmp(text(c), "PLT") != 0) {
                return ERR(c, "`@PLT`以外の指定は未対応です");
            }
            c->pos++;
        }
        if (accept(c, AT_Plus)) {
            if (read_int(c, &out->addend) == -1 || out->addend < 0) {
                return ERR(c, "シンボルオフセットが不正です");
            }
        } else if (accept(c, AT_Minus)) {
            int64_t magnitude;
            if (read_int(c, &magnitude) == -1 || magnitude < 0 || magnitude == INT64_MIN) {
                return ERR(c, "シンボルオフセットが不正です");
            }
            out->addend = -magnitude;
        }
        if (accept(c, AT_LParen)) {
            if (!accept(c, AT_Percent) || !peek_is(c, AT_Ident) || strcmp(text(c), "rip") != 0) {
                return ERR(c, "シンボル参照では`(%rip)`だけ対応しています");
            }
            c->pos++;
            if (!accept(c, AT_RParen) || out->addend < INT32_MIN || out->addend > INT32_MAX) {
                return ERR(c, "シンボルオフセットが不正です");
            }
            out->kind = AO_Mem;
            out->x64 = x64_rip_mem(0);
            return 0;
        }
        if (out->addend != 0) {
            return ERR(c, "シンボルだけのオフセットは未対応です");
        }
        return 0;
    }

    // `disp(%base)`
    int64_t disp = 0;
    if (!peek_is(c, AT_LParen) && read_int(c, &disp) == -1) {
        return -1;
    }
    struct X64Opnd base;
    if (!accept(c, AT_LParen)) {
        return ERR(c, "`(`が必要です(絶対アドレスは未対応)");
    }
    if (read_reg(c, &base) == -1) {
        return -1;
    }
    if (!accept(c, AT_RParen)) {
        return ERR(c, "`)`が必要です(インデックスとスケールは未対応)");
    }
    if (base.size != 8) {
        return ERR(c, "ベースレジスタは64bitだけです");
    }
    if (disp < INT32_MIN || disp > INT32_MAX) {
        return ERR(c, "オフセットが32bitに収まりません");
    }
    out->kind = AO_Mem;
    out->x64 = x64_mem(base.reg, (int32_t)disp);
    return 0;
}

// コードの位置を`align`バイト境界にする
static int align_text(struct Cursor* c, const int64_t align) {
    if (align <= 0 || align > 4096 || (align & (align - 1)) != 0) {
        return ERR(c, "アライメントが不正です");
    }
    struct AsmGen* gen = &c->as->gen;
    const char nop = (char)0x90;
    while (gen->asm_code_len % (size_t)align != 0) {
        if (push_asmcode_to_heap(gen, &nop, 1) == -1) {
            return ERR(c, "メモリの確保に失敗しました");
        }
    }
    if ((uint32_t)align > c->as->text_align) {
        c->as->text_align = (uint32_t)align;
    }
    return 0;
}

// `name`は先頭の`.`を含む
static int directive(struct Cursor* c, const char* name) {
    char arg[AS_MAX_NAME];
    if (strcmp(name, ".text") == 0) {
        return c->pos == c->st->len ? 0 : ERR(c, "`.text`の引数は未対応です");
    }
    if (strcmp(name, ".section") == 0) {
        if (!read_name(c, arg)) {
            return ERR(c, "セクション名が必要です");
        }
        // スタックを実行不可にする指定は、出力に常に含めている
        if (strcmp(arg, ".text") == 0 ||
            (strcmp(arg, ".note.GNU") == 0 && c->pos < c->st->len)) {
            return 0;
        }
        return ERR(c, "未対応のセクションです: %s", arg);
    }
    if (strcmp(name, ".globl") == 0 || strcmp(name, ".global") == 0) {
        do {
            if (!read_name(c, arg)) {
                return ERR(c, "シンボル名が必要です");
            }
            const int sym = as_symbol(c->as, arg);
            if (sym == -1) {
                return -1;
            }
            c->as->syms[sym].global = 1;
        } while (accept(c, AT_Comma));
        return c->pos == c->st->len ? 0 : ERR(c, "余分な引数があります");
    }
    if (strcmp(name, ".comm") == 0) {
        int64_t size, alignment = 1;
        if (!read_name(c, arg) || !accept(c, AT_Comma) || read_int(c, &size) == -1) {
            return ERR(c, "`.comm 名前, サイズ[, アライメント]`が必要です");
        }
        if (accept(c, AT_Comma) && read_int(c, &alignment) == -1) {
            return -1;
        }
        if (c->pos != c->st->len || size <= 0 || size > UINT32_MAX ||
            alignment <= 0 || alignment > UINT32_MAX) {
            return ERR(c, "`.comm`の引数が不正です");
        }
        return as_common_symbol(c->as, arg, (uint32_t)size, (uint32_t)alignment, c->st->line);
    }
    if (strcmp(name, ".type") == 0) {
        if (!read_name(c, arg) || !accept(c, AT_Comma) || !accept(c, AT_At) || !peek_is(c, AT_Ident)) {
            return ERR(c, "`.type 名前, @function`の形だけ対応しています");
        }
        const int sym = as_symbol(c->as, arg);
        if (sym == -1) {
            return -1;
        }
        c->as->syms[sym].is_func = strcmp(text(c), "function") == 0;
        return 0;
    }
    if (strcmp(name, ".p2align") == 0 || strcmp(name, ".align") == 0 || strcmp(name, ".balign") == 0) {
        int64_t v;
        if (read_int(c, &v) == -1) {
            return -1;
        }
        // 2番目以降の引数(埋める値、最大バイト数)は使わない
        if (strcmp(name, ".p2align") == 0) {
            v = v >= 0 && v <= 12 ? (int64_t)1 << v : 0;
        }
        return align_text(c, v);
    }
    // 出力に影響しないもの
    if (strcmp(name, ".size") == 0 || strcmp(name, ".file") == 0 || strcmp(name, ".ident") == 0) {
        return 0;
    }
    return ERR(c, "未対応のディレクティブです: %s", name);
}

int as_statement(struct Assembler* as, const struct AsStmt* st) {
    struct Cursor c = {.as = as, .st = st, .pos = 0};
    char name[AS_MAX_NAME];

    // ラベル。同じ行に続けて命令を書ける
    for (;;) {
        const int start = c.pos;
        if (read_name(&c, name) && accept(&c, AT_Colon)) {
            if (as_define_label(as, name, st->line) == -1) {
                return -1;
            }
            continue;
        }
        c.pos = start;
        break;
    }
    if (c.pos == st->len) {
        return 0;
    }

    if (peek_is(&c, AT_Dot)) {
        // `.section`などの名前だけを読む
        c.pos++;
        if (!peek_is(&c, AT_Ident)) {
            return ERR(&c, "ディレクティブ名が必要です");
        }
        snprintf(name, sizeof(name), ".%s", text(&c));
        c.pos++;
        return directive(&c, name);
    }
    if (!peek_is(&c, AT_Ident)) {
        return ERR(&c, "命令が必要です");
    }
    const char* mnemonic = text(&c);
    c.pos++;

    struct AsOpnd opnds[AS_MAX_OPNDS];
    int n = 0;
    if (c.pos < st->len) {
        do {
            if (n == AS_MAX_OPNDS) {
                return ERR(&c, "オペランドが多すぎます");
            }
            if (read_operand(&c, &opnds[n]) == -1) {
                return -1;
            }
            n++;
        } while (accept(&c, AT_Comma));
    }
    if (c.pos != st->len) {
        return ERR(&c, "オペランドが読めません");
    }
    return as_instruction(as, mnemonic, opnds, n, st->line);
}
