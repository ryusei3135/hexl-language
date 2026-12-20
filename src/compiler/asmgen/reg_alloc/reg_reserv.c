#include "reg_alloc.h"



// 空いているレジスタを探す関数、もし空いているレジスタを見つけたら、
// その番号を返す,もしなかった場合は、`-1`を返す
static int find_unused_reg() {
    for (int idx = 0; reg_alloc.reg_room_len > idx; idx++) {
        if (reg_alloc.reg_room[idx] == RS_Available) {
            return idx;
        }
    }

    return -1;
}


// val_idx引数は、irのval_idx
// 戻り値にレジスタの番号を返す、スタックの場合は、`-1`
int bind_reg_to_val_idx(NodeIdx val_idx) {
    int reg = find_unused_reg();
    // レジスタが見つか名なかった場合、スタックに置く
    if (reg == -1) {
        return -1;
    } else {
        reg_alloc.reg_idx_bind[reg] = val_idx;
    }
    return reg;
}