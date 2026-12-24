#include "reg_alloc.h"
#include "asmgen.h"
#include "../asmgen_common.h"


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

// 指定された番号のレジスタを予約する
int reserv_reg(int reg_num) {
    if (reg_num >= reg_alloc.reg_room_len) {
        LOG_ERR("この番号のレジスタはありません -> %d", reg_num);
        return -1;
    }
    reg_alloc.reg_room[reg_num] = RS_InUsed;
    return 0;
}

// irのidxに紐づいているレジスタを解放
int release_reg_by_val_idx(NodeIdx val_idx) {
    // レジスタの中から、val_idxを探す
    for (int idx = 0; idx < reg_alloc.reg_room_len; idx++) {
        if (reg_alloc.reg_idx_bind[idx] == (int)val_idx) {
            if (reg_alloc.reg_room[idx] == RS_InUsed) {
                reg_alloc.reg_room[idx] = RS_Available;
                reg_alloc.reg_idx_bind[idx] = -1;
                return 0;
            } else {
                LOG_ERR("このレジスタはすでに空いています dobule free");
                return -4;
            }
        }
    }
    LOG_ERR("idxが登録されていません");
    return -5;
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
        reg_alloc.reg_room[reg] = RS_InUsed;
    }
    return reg;
}


// idxに紐図いているレジスタの番号を取得する関数なければ、-1
int find_reg_idx_by_val_idx(NodeIdx val_idx) {
    for (int idx = 0; idx < reg_alloc.reg_room_len; idx++) {
        if (reg_alloc.reg_idx_bind[idx] == (int)val_idx) {
            return idx;
        }
    }

    return -1;
}