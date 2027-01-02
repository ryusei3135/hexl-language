#pragma once

/*
*  GAS(AT&T記法, x86-64)のアセンブラ
*  字句解析は`compiler/lex`、命令のエンコードは`compiler/codegen/x64`を使う
*/

#include <stddef.h>
#include <stdint.h>

#include "common.h"
#include "../compiler/codegen/asmgen_common.h"
#include "../compiler/codegen/x64/encode.h"


#define AS_MAX_TKNS 64
#define AS_MAX_NAME 256
#define AS_MAX_OPNDS 2

// lexerの`TknKind`に、lexerが扱わないGASの記号を足したもの
enum AsTknKind {
    AT_Ident,
    AT_Num,
    AT_Str,
    AT_Dot,
    AT_Colon,
    AT_Comma,
    AT_LParen,
    AT_RParen,
    AT_Plus,
    AT_Minus,
    AT_Percent,
    AT_Dollar,
    AT_At,
    AT_Other,
};

struct AsTkn {
    enum AsTknKind kind;
    // 識別子、数値、文字列のときだけ。それ以外はNULL
    char* text;
};

// 1文ぶんのトークン
struct AsStmt {
    struct AsTkn tkns[AS_MAX_TKNS];
    int len;
    int line;
};

enum AsOpndKind {
    AO_Reg,
    AO_Imm,
    AO_Mem,
    AO_Sym,     /* `jmp`, `call`の飛び先 */
};

struct AsOpnd {
    enum AsOpndKind kind;
    // AO_Sym以外はエンコーダにそのまま渡す
    struct X64Opnd x64;
    char sym[AS_MAX_NAME];
    int64_t addend;
};

struct AsSym {
    char* name;
    uint32_t off;
    int defined;
    int global;
    int is_func;
    int is_bss;
};

enum AsRelocType {
    AS_R_X86_64_PC32 = 2,
    AS_R_X86_64_PLT32 = 4,
};

// 外部シンボルを参照する`call`/`jmp`の位置
struct AsReloc {
    uint32_t pos;
    uint32_t sym;
    enum AsRelocType type;
    int64_t addend;
};

struct Assembler {
    // 機械語は`gen.asm_code`にたまる
    struct AsmGen gen;
    struct AsSym* syms;
    uint32_t syms_len, syms_cap;
    // `Fixup`の`name`/`id`は`syms`の添字
    struct Fixup* fixups;
    uint32_t fixups_len, fixups_cap;
    struct AsReloc* relocs;
    uint32_t relocs_len, relocs_cap;
    uint32_t text_align;
    uint32_t bss_size;
    uint32_t bss_align;
    const char* file;
};

// scan.c: ソースを文に分けて、文ごとに`handle`を呼ぶ
int as_scan(const char* src, size_t len,
    int (*handle)(struct Assembler*, const struct AsStmt*), struct Assembler* as);

// parse.c
int as_statement(struct Assembler* as, const struct AsStmt* st);

// insn.c
int as_instruction(struct Assembler* as, const char* mnemonic,
    const struct AsOpnd* opnds, int opnds_len, int line);

// symbol.c
int as_init(struct Assembler* as, const char* file);
void as_del(struct Assembler* as);
int as_error(const struct Assembler* as, int line, const char* fmt, ...);
// なければ追加する。失敗は-1
int as_symbol(struct Assembler* as, const char* name);
int as_define_label(struct Assembler* as, const char* name, int line);
int as_push_fixup(struct Assembler* as, struct Fixup fixup);
int as_push_reloc(struct Assembler* as, struct AsReloc reloc);
int as_common_symbol(struct Assembler* as, const char* name,
    uint32_t size, uint32_t alignment, int line);
// 全部の文を処理した後で、飛び先を埋める
int as_link(struct Assembler* as);

// obj.c
int as_write_object(const struct Assembler* as, const char* path);


// assembler.c
// 1行(`;`で区切れば複数の命令)を機械語にして`out`の末尾に足す。失敗は-1。
// 1行だけで完結しないもの(ラベル、`jmp`や`call`の飛び先、シンボル)は使えない
int as_encode_line(struct AsmGen* out, const char* line);

// main
int assemble_api(const char* file_name);