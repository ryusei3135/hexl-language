#include "node.h"
#include "common.h"


int init_nodes(struct Nodes* self) {
    // メモリの確保
    #define MALLOC_NODE_IDX (NodeIdx*)malloc(sizeof(NodeIdx) * INIT_MALLOC_MEM_LEN);
    self->kind = (enum NodeKind*)malloc(sizeof(enum NodeKind) * INIT_MALLOC_MEM_LEN);
    self->left = MALLOC_NODE_IDX
    self->right = MALLOC_NODE_IDX
    if (self->kind == NULL || self->left == NULL || self->right == NULL) {
        free(self->kind);
        free(self->left);
        free(self->right);
        return -1;
    }

    // ノードのメモリの情報の初期化
    self->node_cap = INIT_MALLOC_MEM_LEN;
    self->node_len = 0;

    #undef MALLOC_NODE_IDX
}

void del_nodes(struct Nodes* self) {
    free(self->kind);
    free(self->left);
    free(self->right);

    self->node_cap = 0;
    self->node_len = 0;
}