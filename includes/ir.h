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
    uint32_t count_stack_size;
};


// ここで、パーサーで作った情報はすべて解放する
void del_IR(struct IR* ir);
int init_IR(struct IR* ir, struct Nodes* n, struct Scopes* s, struct FuncNodes* f);
int gen_ssa_ir(struct IR* ir);
NodeIdx make_ty_ir_node(struct IR* ir, NodeIdx ty_idx);