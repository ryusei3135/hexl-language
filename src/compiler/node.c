#include "node.h"
#include "common.h"


int init_nodes(struct Nodes* self) {
    self->kind = (enum NodeKind*)malloc(sizeof(enum NodeKind) * INIT_MALLOC_MEM_LEN);
    self->left = (NodeIdx*)malloc(sizeof(NodeIdx) * INIT_MALLOC_MEM_LEN);
    self->right = (NodeIdx*)malloc(sizeof(NodeIdx) * INIT_MALLOC_MEM_LEN);
    if (self->kind == NULL || self->left == NULL || self->right == NULL) {
        free(self->kind);
        free(self->left);
        free(self->right);
        return -1;
    }

    // ノードのメモリの情報の初期化
    self->node_cap = INIT_MALLOC_MEM_LEN;
    self->node_len = 0;
    return 0;
}

void del_nodes(struct Nodes* self) {
    free(self->kind);
    free(self->left);
    free(self->right);

    self->node_cap = 0;
    self->node_len = 0;
}

// ノードを追加する関数
int push_nodes(struct Nodes* n, const enum NodeKind k, NodeIdx l, NodeIdx r) {
    if (n->node_len == n->node_cap) {
        if (n->node_cap > INT32_MAX - INIT_MALLOC_MEM_LEN) {
            return -1;
        }

        int new_cap = n->node_cap + INIT_MALLOC_MEM_LEN;
        enum NodeKind* kinds = (enum NodeKind*)realloc(
            n->kind, sizeof(enum NodeKind) * (size_t)new_cap);
        if (kinds == NULL) {
            return -1;
        }
        NodeIdx* left = (NodeIdx*)realloc(
            n->left, sizeof(NodeIdx) * (size_t)new_cap);
        if (left == NULL) {
            n->kind = kinds;
            return -1;
        }
        NodeIdx* right = (NodeIdx*)realloc(
            n->right, sizeof(NodeIdx) * (size_t)new_cap);
        if (right == NULL) {
            n->kind = kinds;
            n->left = left;
            return -1;
        }

        n->kind = kinds;
        n->left = left;
        n->right = right;
        n->node_cap = new_cap;
    }

    int idx = n->node_len;
    n->kind[idx] = k;
    n->left[idx] = l;
    n->right[idx] = r;
    n->node_len++;
    return idx;
}