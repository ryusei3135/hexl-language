#pragma once

#include "common.h"


#define INIT_MALLOC_MEM_LEN (16)


enum NodeKind: char {
    NumLiteral,
    Add,
    Sub,
    Mul,
    Div,

    ScopeNode,

    // 変数
    Var,
    DefVar,
    DefAllVar,
    Param,
    ParamBranch,
    NullParam,
    // 構文
    Return,
    // 型
    TyName,
    Ptr,
    // left= base ty
    // right= name idx
    ContrTy,
    OwnerTy,
};

struct Nodes {
    // astのノード本体
    enum NodeKind* kind;
    NodeIdx* left;
    NodeIdx* right;
    // ノードの長さとメモリの長さ
    int node_len;
    int node_cap;
};

struct Scopes {
    NodeIdx* idxs;
    int len;
    int cap;
};


// scope
int init_scopes(struct Scopes* self);
void del_scopes(struct Scopes* self);
// ノードを追加する関数
int push_scopes(struct Scopes* n, const NodeIdx new_idx);
NodeIdx scopes_get(const struct Scopes* self, int idx);

// nodes
// 初期化する関数
int init_nodes(struct Nodes* self);
// メモリを解放する関数
void del_nodes(struct Nodes* self);
// ノードを追加する関数
int push_nodes(struct Nodes* self, const enum NodeKind kind, NodeIdx left, NodeIdx right);
