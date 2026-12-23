#pragma once

#include "common.h"



enum NodeKind: char {
    // leftにstr_tableのidx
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
    NullTy,
    Ptr,
    MemStack,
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


// 関数の情報
struct FuncNodes {
    NodeIdx* func_name_idx;
    NodeIdx* param_idx;
    NodeIdx* ret_ty_idx;
    // body
    // nodeの種類でleftにstart, righrにendがあるから一つで十分
    NodeIdx* body_start;

    uint32_t node_len;
    uint32_t node_cap;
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

const char* get_node_kind_txt(const enum NodeKind kind);

// func_node
void del_func_nodes(struct FuncNodes* self);
int init_func_nodes(struct FuncNodes* self);
int push_func_nodes(
    struct FuncNodes* self, 
    const NodeIdx n, 
    const NodeIdx p, 
    const NodeIdx s,
    const NodeIdx ret_ty
);
NodeIdx get_current_func_ret_idx(const struct FuncNodes* self);