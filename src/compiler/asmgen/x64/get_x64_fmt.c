/*
*  x64のアセンブリコードのレジスタやニーモニックなどを返す
*/

#include "x64.h"
#include "asmgen.h"

// # 挿入するもの
// 1. movのサイズ
// 2. 2src
// 3. 1dst
// 4. 演算のニーモニック
// 5. 3src
// 6. 1dst
static const char* calcul_fmt = "mov%c %s, %s\n   %s %s, %s\n";
static const char* mov_fmt = "mov%c %s, %s\n";
static const char* reg_fmt = "%%%s";
static char reg_buf[16];


const char* get_x64_register_txt(NodeIdx reg_number, enum OpSize size) {
    if ((unsigned int)size >= sizeof(x64_register_map) / sizeof(x64_register_map[0]) ||
        reg_number >= sizeof(x64_register_map[0]) / sizeof(x64_register_map[0][0])) {
        return NULL;
    }

    snprintf(reg_buf, sizeof(char)*16, reg_fmt, x64_register_map[size][reg_number]);
    return reg_buf;
}

const char* get_x64_mnemonic_txt(enum InstructionKind mnemo) {
    return x64_mnemonic_map[mnemo];
}

const char* get_x64_calcul_fmt() {
    return calcul_fmt;
}

const char* get_x64_mov_fmt() {
    return mov_fmt;
}

const char* stack_frame_start() {
    return "    pushq %%rbp\n    movq %%rsp, %%rbp\n    subq $%d, %%rsp\n";
}

const char* stack_frame_end() {
    return "    leave\n";
}