#pragma once


#include <stdint.h>

// 基本型の定義
typedef uint16_t Elf64_Half;
typedef uint32_t Elf64_Word;
typedef int32_t  Elf64_Sword;
typedef uint64_t Elf64_Xword;
typedef int64_t  Elf64_Sxword;
typedef uint64_t Elf64_Addr;
typedef uint64_t Elf64_Off;

#define EI_NIDENT 16

// 1. ELFヘッダ (64バイト)
struct Elf64_Ehdr {
    unsigned char e_ident[EI_NIDENT]; // マジックナンバーなど
    Elf64_Half    e_type;             // ファイルタイプ (2: 実行ファイル, 1: オブジェクト)
    Elf64_Half    e_machine;          // アーキテクチャ (0x3E: x86-64, 0xB7: AArch64)
    Elf64_Word    e_version;          // ELFバージョン (1)
    Elf64_Addr    e_entry;            // エントリポイントの仮想アドレス
    Elf64_Off     e_phoff;            // プログラムヘッダテーブルのオフセット
    Elf64_Off     e_shoff;            // セクションヘッダテーブルのオフセット
    Elf64_Word    e_flags;            // プロセッサ固有フラグ (0)
    Elf64_Half    e_ehsize;           // ELFヘッダのサイズ (64)
    Elf64_Half    e_phentsize;        // プログラムヘッダ1つのサイズ (56)
    Elf64_Half    e_phnum;            // プログラムヘッダの数
    Elf64_Half    e_shentsize;        // セクションヘッダ1つのサイズ (64)
    Elf64_Half    e_shnum;            // セクションヘッダの数
    Elf64_Half    e_shstrndx;         // セクション名文字列テーブルのインデックス
};

// 2. プログラムヘッダ (56バイト) - 実行ファイル出力時に必要
struct Elf64_Phdr {
    Elf64_Word    p_type;             // セグメントタイプ (1: PT_LOAD)
    Elf64_Word    p_flags;            // 権限フラグ (1: X, 2: W, 4: R -> 5: R+X, 7: R+W+X)
    Elf64_Off     p_offset;           // ファイル内のオフセット
    Elf64_Addr    p_vaddr;            // メモリ上の仮想アドレス
    Elf64_Addr    p_paddr;            // 物理アドレス (通常は p_vaddr と同じ)
    Elf64_Xword   p_filesz;           // ファイル内でのセグメントサイズ
    Elf64_Xword   p_memsz;            // メモリ上でのセグメントサイズ
    Elf64_Xword   p_align;            // アライメント (通常 0x1000 または 0x200000)
};

// 3. セクションヘッダ (64バイト) - オブジェクトファイル(.o)出力時に必要
struct Elf64_Shdr {
    Elf64_Word    sh_name;            // セクション名 (.shstrtab内のオフセット)
    Elf64_Word    sh_type;            // セクションタイプ (1: PROGBITS, 2: SYMTAB, 3: STRTAB)
    Elf64_Xword   sh_flags;           // フラグ (1: WRITE, 2: ALLOC, 4: EXECINSTR)
    Elf64_Addr    sh_addr;            // メモリ上のアドレス (オブジェクトファイルなら 0)
    Elf64_Off     sh_offset;          // ファイル内のオフセット
    Elf64_Xword   sh_size;            // セクションのサイズ
    Elf64_Word    sh_link;            // 関連セクションのインデックス
    Elf64_Word    sh_info;            // 追加情報
    Elf64_Xword   sh_addralign;       // アライメント (1, 4, 8, 16など)
    Elf64_Xword   sh_entsize;         // 固定長エントリのサイズ (シンボルテーブル等で使用)
};


struct Elf64_Ehdr gen_elf_header();
struct Elf64_Phdr gen_elf_phdr(const Elf64_Xword total_size);


char* make_ehdr_bytecode(const struct Elf64_Ehdr *ehdr);
char* make_phdr_bytecode(const struct Elf64_Phdr *phdr);