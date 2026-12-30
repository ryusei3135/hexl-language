#include "elf.h"



#define ET_EXEC 2

#define EM_X86_64 0x3E


// elfヘッダの情報を生成
struct Elf64_Ehdr gen_elf_header() {
    struct Elf64_Ehdr elf_header = {
        .e_ident = { 0x7F, 'E', 'L', 'F', 2, 1, 1, 0, 0,0,0,0,0,0,0,0 },
        .e_type = ET_EXEC,
        .e_machine = EM_X86_64,
        .e_version = 1,
        .e_entry = 0x400078, // entry
        .e_phoff = 64,
        .e_shoff = 0, // section header
        .e_flags = 0,
        .e_ehsize = 64, // elfヘッダのサイズ
        .e_phentsize = 56, // プログラムヘッダのサイズ
        .e_phnum = 1, // プログラムヘッダの数
        .e_shentsize = 0,          // セクションヘッダなし
        .e_shnum     = 0,          // セクションヘッダなし
        .e_shstrndx  = 0           // セクションヘッダなし
    };
    return elf_header;
}


struct Elf64_Phdr gen_elf_phdr(const Elf64_Xword total_size) {
    struct Elf64_Phdr phdr = {
        .p_type   = 1,             // PT_LOAD
        .p_flags  = 5,             // PF_R | PF_X (もしコード領域に書き込むなら 7 = R|W|X)
        .p_offset = 0,
        .p_vaddr  = 0x400000,
        .p_paddr  = 0x400000,
        .p_filesz = total_size,
        .p_memsz  = total_size,
        .p_align  = 0x1000,
    };

    return phdr;
}