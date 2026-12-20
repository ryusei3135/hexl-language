#pragma once

/*
*  ノードなどを表示するなどのデバッグするときに使うコードを記述する
*/


#include "node.h"
#include "ssa.h"


void print_nodes(const struct Nodes* nodes);
void print_func_node(const struct FuncNodes* func_nodes, const struct Nodes* nodes);
void print_ir(const struct Instructions* instructions);