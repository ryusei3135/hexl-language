#pragma once

#include "ssa.h"
#include "node.h"


struct IR {
    struct Instructions ssa;
    // パーサーで作ったノードとスコープの情報
    struct Nodes* nodes;
    struct Scopes* scopes;
};


// ここで、パーサーで作った情報はすべて解放する
void del_IR(struct IR* ir);
int init_IR(struct IR* ir, const struct Nodes* n, const struct Scopes* s);