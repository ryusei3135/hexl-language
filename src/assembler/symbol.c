/*
*  シンボル(ラベル)の管理と、飛び先の解決
*/

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "as.h"


// 配列に1要素ぶんの空きを作る
static int reserve(void** ptr, uint32_t* cap, const uint32_t len, const size_t elem) {
    if (len < *cap) {
        return 0;
    }
    const uint32_t new_cap = *cap == 0 ? 16 : *cap * 2;
    void* tmp = realloc(*ptr, elem * new_cap);
    if (tmp == NULL) {
        fprintf(stderr, "as: メモリの確保に失敗しました\n");
        return -1;
    }
    *ptr = tmp;
    *cap = new_cap;
    return 0;
}

int as_init(struct Assembler* as, const char* file) {
    memset(as, 0, sizeof(*as));
    as->file = file;
    as->text_align = 1;
    as->bss_align = 1;
    return init_asmgen(&as->gen, X86_64) == 0 ? 0 : -1;
}

void as_del(struct Assembler* as) {
    for (uint32_t i = 0; i < as->syms_len; i++) {
        free(as->syms[i].name);
    }
    free(as->syms);
    free(as->fixups);
    free(as->relocs);
    del_asmgen(&as->gen);
}

// 常に-1を返す
int as_error(const struct Assembler* as, int line, const char* fmt, ...) {
    fprintf(stderr, "%s:%d: error: ", as->file, line);
    va_list args;
    va_start(args, fmt);
    vfprintf(stderr, fmt, args);
    va_end(args);
    fputc('\n', stderr);
    return -1;
}

int as_symbol(struct Assembler* as, const char* name) {
    for (uint32_t i = 0; i < as->syms_len; i++) {
        if (strcmp(as->syms[i].name, name) == 0) {
            return (int)i;
        }
    }
    if (reserve((void**)&as->syms, &as->syms_cap, as->syms_len, sizeof(*as->syms)) == -1) {
        return -1;
    }
    char* copy = (char*)malloc(strlen(name) + 1);
    if (copy == NULL) {
        return -1;
    }
    strcpy(copy, name);
    as->syms[as->syms_len] = (struct AsSym){.name = copy};
    return (int)as->syms_len++;
}

int as_define_label(struct Assembler* as, const char* name, int line) {
    const int sym = as_symbol(as, name);
    if (sym == -1) {
        return -1;
    }
    if (as->syms[sym].defined) {
        return as_error(as, line, "ラベルが2回定義されています: %s", name);
    }
    as->syms[sym].defined = 1;
    as->syms[sym].off = (uint32_t)as->gen.asm_code_len;
    return 0;
}

int as_push_fixup(struct Assembler* as, struct Fixup fixup) {
    if (reserve((void**)&as->fixups, &as->fixups_cap, as->fixups_len, sizeof(*as->fixups)) == -1) {
        return -1;
    }
    as->fixups[as->fixups_len++] = fixup;
    return 0;
}

int as_push_reloc(struct Assembler* as, struct AsReloc reloc) {
    if (reserve((void**)&as->relocs, &as->relocs_cap, as->relocs_len, sizeof(*as->relocs)) == -1) {
        return -1;
    }
    as->relocs[as->relocs_len++] = reloc;
    return 0;
}

int as_common_symbol(struct Assembler* as, const char* name,
    const uint32_t size, const uint32_t alignment, const int line) {
    if (size == 0 || alignment == 0 || alignment > 4096 ||
        (alignment & (alignment - 1)) != 0) {
        return as_error(as, line, "`.comm`のサイズまたはアライメントが不正です");
    }
    const int idx = as_symbol(as, name);
    if (idx < 0) {
        return -1;
    }
    struct AsSym* sym = &as->syms[idx];
    if (sym->defined) {
        return as_error(as, line, "シンボルが重複しています: %s", name);
    }
    if (as->bss_size > UINT32_MAX - (alignment - 1)) {
        return as_error(as, line, "`.bss`領域が大きすぎます");
    }
    const uint32_t offset = (as->bss_size + alignment - 1) & ~(alignment - 1);
    if (offset > UINT32_MAX - size) {
        return as_error(as, line, "`.bss`領域が大きすぎます");
    }
    sym->defined = 1;
    sym->is_bss = 1;
    sym->off = offset;
    as->bss_size = offset + size;
    if (alignment > as->bss_align) {
        as->bss_align = alignment;
    }
    return 0;
}

int as_link(struct Assembler* as) {
    for (uint32_t i = 0; i < as->fixups_len; i++) {
        const struct Fixup* f = &as->fixups[i];
        const uint32_t sym = f->kind == FX_Call ? f->name : f->id;
        const struct AsSym* s = &as->syms[sym];
        // ローカルなラベルはここで埋める。それ以外はリンカに任せる
        if (s->defined && !s->global && !s->is_bss) {
            x64_patch_rel32(&as->gen, f->pos, s->off);
            continue;
        }
        if (!s->defined && strncmp(s->name, ".L", 2) == 0) {
            fprintf(stderr, "%s: error: ラベルがありません: %s\n", as->file, s->name);
            return -1;
        }
        if (as_push_reloc(as, (struct AsReloc){
                .pos = f->pos, .sym = sym,
                .type = AS_R_X86_64_PLT32, .addend = -4}) < 0) {
            return -1;
        }
    }
    return 0;
}
