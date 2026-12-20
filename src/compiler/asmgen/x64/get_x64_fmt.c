/*
*  x64のアセンブリコードのレジスタやニーモニックなどを返す
*/

#include "x64.h"
#include "asmgen.h"



const char* get_x64_register_txt(NodeIdx reg_number, enum OpSize size) {
    if ((unsigned int)size >= sizeof(x64_register_map) / sizeof(x64_register_map[0]) ||
        reg_number >= sizeof(x64_register_map[0]) / sizeof(x64_register_map[0][0])) {
        return NULL;
    }

    return x64_register_map[size][reg_number];
}

const char* get_x64_mnemonic_txt(enum InstructionKind mnemo) {
    return x64_mnemonic_map[mnemo];
}