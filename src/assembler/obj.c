/*
*  ELF64のリロケータブルオブジェクト(.o)を書き出す
*/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "as.h"
#include "../objfmt/objfmt.h"


#define ET_REL 1
#define SHT_PROGBITS 1
#define SHT_SYMTAB 2
#define SHT_STRTAB 3
#define SHT_RELA 4
#define SHT_NOBITS 8
#define SHF_WRITE 1
#define SHF_ALLOC 2
#define SHF_EXECINSTR 4
#define SHF_INFO_LINK 0x40
#define STB_GLOBAL 1
#define STT_FUNC 2
struct Sym {
    Elf64_Word st_name;
    unsigned char st_info;
    unsigned char st_other;
    Elf64_Half st_shndx;
    Elf64_Addr st_value;
    Elf64_Xword st_size;
};

struct Rela {
    Elf64_Addr r_offset;
    Elf64_Xword r_info;
    Elf64_Sxword r_addend;
};

enum { SEC_Null, SEC_Text, SEC_Rela, SEC_Symtab, SEC_Strtab, SEC_Note, SEC_Bss, SEC_Shstrtab, SEC_Len };

// ファイルに書いた位置を数えながら、`align`にそろえて書く
static int put(FILE* fp, const void* data, const size_t size, const size_t align,
    struct Elf64_Shdr* sh) {
    while (ftell(fp) % (long)align != 0) {
        if (fputc(0, fp) == EOF) return -1;
    }
    sh->sh_offset = (Elf64_Off)ftell(fp);
    sh->sh_size = size;
    sh->sh_addralign = align;
    return size == 0 || fwrite(data, 1, size, fp) == size ? 0 : -1;
}

static int put_bss(FILE* fp, const uint32_t size, const uint32_t align,
    struct Elf64_Shdr* sh) {
    const long pos = ftell(fp);
    if (pos < 0) {
        return -1;
    }
    const size_t pad = ((size_t)align - (size_t)pos % align) % align;
    for (size_t i = 0; i < pad; i++) {
        if (fputc(0, fp) == EOF) {
            return -1;
        }
    }
    sh->sh_offset = (Elf64_Off)ftell(fp);
    sh->sh_size = size;
    sh->sh_addralign = align;
    return 0;
}

// `.L`で始まるラベルはシンボルに含めない
static int is_listed(const struct AsSym* s) {
    return s->global || !s->defined || s->is_bss || strncmp(s->name, ".L", 2) != 0;
}

static int is_global(const struct AsSym* s) {
    // 定義のないシンボルは外部参照
    return s->global || !s->defined;
}

int as_write_object(const struct Assembler* as, const char* path) {
    static const char shstrtab[] =
        "\0.text\0.rela.text\0.symtab\0.strtab\0.note.GNU-stack\0.bss\0.shstrtab";
    static const Elf64_Word names[SEC_Len] = {0, 1, 7, 18, 26, 34, 50, 55};

    size_t str_len = 1;
    for (uint32_t i = 0; i < as->syms_len; i++) {
        str_len += strlen(as->syms[i].name) + 1;
    }
    char* strtab = (char*)calloc(str_len, 1);
    struct Sym* syms = (struct Sym*)calloc(as->syms_len + 1, sizeof(*syms));
    uint32_t* index = (uint32_t*)calloc(as->syms_len + 1, sizeof(*index));
    struct Rela* relas = (struct Rela*)calloc(as->relocs_len + 1, sizeof(*relas));
    FILE* fp = NULL;
    int result = -1;
    if (strtab == NULL || syms == NULL || index == NULL || relas == NULL) {
        fprintf(stderr, "as: メモリの確保に失敗しました\n");
        goto end;
    }

    // ローカルシンボルを先に並べる必要がある
    uint32_t sym_len = 1;
    uint32_t first_global = 1;
    size_t str_pos = 1;
    for (int global = 0; global <= 1; global++) {
        for (uint32_t i = 0; i < as->syms_len; i++) {
            const struct AsSym* s = &as->syms[i];
            if (!is_listed(s) || is_global(s) != global) {
                continue;
            }
            syms[sym_len] = (struct Sym){
                .st_name = (Elf64_Word)str_pos,
                .st_info = (unsigned char)((global ? STB_GLOBAL << 4 : 0) | (s->is_func ? STT_FUNC : 0)),
                .st_shndx = s->defined ? (s->is_bss ? SEC_Bss : SEC_Text) : 0,
                .st_value = s->defined ? s->off : 0,
            };
            strcpy(strtab + str_pos, s->name);
            str_pos += strlen(s->name) + 1;
            index[i] = sym_len++;
        }
        if (global == 0) {
            first_global = sym_len;
        }
    }
    for (uint32_t i = 0; i < as->relocs_len; i++) {
        relas[i] = (struct Rela){
            .r_offset = as->relocs[i].pos,
            .r_info = ((Elf64_Xword)index[as->relocs[i].sym] << 32) | as->relocs[i].type,
            .r_addend = as->relocs[i].addend,
        };
    }

    fp = fopen(path, "wb");
    if (fp == NULL) {
        perror(path);
        goto end;
    }
    struct Elf64_Shdr sh[SEC_Len] = {0};
    struct Elf64_Ehdr ehdr = gen_elf_header();
    ehdr.e_type = ET_REL;
    ehdr.e_entry = 0;
    ehdr.e_phoff = 0;
    ehdr.e_phentsize = 0;
    ehdr.e_phnum = 0;
    ehdr.e_shentsize = sizeof(struct Elf64_Shdr);
    ehdr.e_shnum = SEC_Len;
    ehdr.e_shstrndx = SEC_Shstrtab;

    for (int i = 0; i < SEC_Len; i++) {
        sh[i].sh_name = names[i];
    }
    sh[SEC_Text].sh_type = SHT_PROGBITS;
    sh[SEC_Text].sh_flags = SHF_ALLOC | SHF_EXECINSTR;
    sh[SEC_Rela].sh_type = SHT_RELA;
    sh[SEC_Rela].sh_flags = SHF_INFO_LINK;
    sh[SEC_Rela].sh_link = SEC_Symtab;
    sh[SEC_Rela].sh_info = SEC_Text;
    sh[SEC_Rela].sh_entsize = sizeof(struct Rela);
    sh[SEC_Symtab].sh_type = SHT_SYMTAB;
    sh[SEC_Symtab].sh_link = SEC_Strtab;
    sh[SEC_Symtab].sh_info = first_global;
    sh[SEC_Symtab].sh_entsize = sizeof(struct Sym);
    sh[SEC_Strtab].sh_type = SHT_STRTAB;
    sh[SEC_Note].sh_type = SHT_PROGBITS;
    sh[SEC_Bss].sh_type = SHT_NOBITS;
    sh[SEC_Bss].sh_flags = SHF_WRITE | SHF_ALLOC;
    sh[SEC_Shstrtab].sh_type = SHT_STRTAB;

    // ヘッダはセクションの位置が決まってから書き直す
    if (fwrite(&ehdr, sizeof(ehdr), 1, fp) != 1 ||
        put(fp, as->gen.asm_code, as->gen.asm_code_len, as->text_align, &sh[SEC_Text]) == -1 ||
        put(fp, relas, sizeof(*relas) * as->relocs_len, 8, &sh[SEC_Rela]) == -1 ||
        put(fp, syms, sizeof(*syms) * sym_len, 8, &sh[SEC_Symtab]) == -1 ||
        put(fp, strtab, str_pos, 1, &sh[SEC_Strtab]) == -1 ||
        put(fp, NULL, 0, 1, &sh[SEC_Note]) == -1 ||
        put_bss(fp, as->bss_size, as->bss_align, &sh[SEC_Bss]) == -1 ||
        put(fp, shstrtab, sizeof(shstrtab), 1, &sh[SEC_Shstrtab]) == -1) {
        goto write_error;
    }
    while (ftell(fp) % 8 != 0) {
        if (fputc(0, fp) == EOF) goto write_error;
    }
    ehdr.e_shoff = (Elf64_Off)ftell(fp);
    if (fwrite(sh, sizeof(sh[0]), SEC_Len, fp) != SEC_Len ||
        fseek(fp, 0, SEEK_SET) != 0 ||
        fwrite(&ehdr, sizeof(ehdr), 1, fp) != 1) {
        goto write_error;
    }
    result = 0;
    goto end;

write_error:
    perror(path);
end:
    if (fp != NULL && fclose(fp) != 0) {
        perror(path);
        result = -1;
    }
    free(strtab);
    free(syms);
    free(index);
    free(relas);
    return result;
}
