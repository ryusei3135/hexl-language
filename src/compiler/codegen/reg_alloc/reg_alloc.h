#pragma once


#include "common.h"


enum RegStatus {
    RS_InUsed,
    RS_Available,
};

struct RegAllocator {
    enum RegStatus reg_room[64];
    // `reg_room`とは一対一でつながっている、例`rax`などのレジスタを使用するなら、
    // `reg_idx_bind[0]`は使っているirのidx
    // `-1`の場合は、未使用
    int reg_idx_bind[64];
    int reg_room_len;
};


extern struct RegAllocator reg_alloc;

// reg_alloc.c
void init_reg_allocator(int reg_room_len);

// reg_reserv.c
int reserv_reg(int reg_num);
int release_reg_by_val_idx(NodeIdx val_idx);
int bind_reg_to_val_idx(NodeIdx val_idx);
int find_reg_idx_by_val_idx(NodeIdx val_idx);
