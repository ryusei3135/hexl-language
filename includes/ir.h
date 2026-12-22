#pragma once

#include "ssa.h"
#include "node.h"


struct IR {
    struct Instructions ssa;
    // パーサーで作ったノードとスコープの情報
    struct Nodes* nodes;
    struct Scopes* scopes;
    struct FuncNodes* func_nodes;

    uint32_t val_idx_count;
};


// ここで、パーサーで作った情報はすべて解放する
void del_IR(struct IR* ir);
int init_IR(struct IR* ir, struct Nodes* n, struct Scopes* s, struct FuncNodes* f);
int gen_ssa_ir(struct IR* ir);
// 新しくスタックフレームを作成する
int make_new_stack_frame(struct Instructions* self);
int get_stack_frame_idx(struct Instructions* self, enum OpSize new_size);

// resolve_ty.c
int resolve_ty_byte(const enum OpSize s);