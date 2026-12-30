#include "common.h"

#include "elf.h"


static char ehdr_buf[sizeof(struct Elf64_Ehdr)];
static char phdr_buf[sizeof(struct Elf64_Phdr)];


char* make_ehdr_bytecode(const struct Elf64_Ehdr *ehdr) {
    memcpy(ehdr_buf, &ehdr, sizeof(struct Elf64_Ehdr));
    return ehdr_buf;
}

char* make_phdr_bytecode(const struct Elf64_Phdr *phdr) {
    memcpy(phdr_buf, &phdr, sizeof(struct Elf64_Phdr));
    return phdr_buf;
}