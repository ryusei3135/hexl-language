#include "reg_alloc.h"
#include "../asmgen_common.h"


struct RegAllocator reg_alloc = {0};


// `RegAllocator`の初期化
void init_reg_allocator(int reg_room_len) {
    // レジスタをすべて使用可能にする
    for (int idx = 0; reg_room_len > idx; idx++) {
        reg_alloc.reg_room[idx] = RS_Available;
        reg_alloc.reg_idx_bind[idx] = -1;
    }

    reg_alloc.reg_room_len = reg_room_len;
}