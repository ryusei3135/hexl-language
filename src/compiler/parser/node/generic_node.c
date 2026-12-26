#include "node_mem.h"


// 構造体のジェネリックの初期化
int init_struct_generic_node(struct StructDefNodes* self) {
    self->generic_idx = (uint32_t**)calloc(INIT_MALLOC_MEM_LEN, sizeof(uint32_t*));
    self->generic_cap = (uint32_t*)calloc(INIT_MALLOC_MEM_LEN, sizeof(uint32_t));
    self->generic_len = (uint32_t*)calloc(INIT_MALLOC_MEM_LEN, sizeof(uint32_t));
    if (self->generic_idx == NULL || self->generic_cap == NULL || self->generic_len == NULL) {
        return ErrMemAllocFailed;
    }

    return 0;
}


int add_struct_generic_ty(struct StructDefNodes* self, const NodeIdx node_idx) {
    const NodeIdx now_idx = self->len - 1;
    if (self->generic_cap[now_idx] <= self->generic_len[now_idx]) {
        int new_cap = self->generic_cap[now_idx] + INIT_MALLOC_MEM_LEN;

        REALLOC_NODE_IDX(i, self->generic_idx[now_idx]);
        if (i == NULL) {
            return ErrMemAllocFailed;
        }

        self->field_cap[now_idx] = new_cap;
    }

    self->generic_idx[now_idx][self->generic_len[now_idx]] = node_idx;
    self->generic_len[now_idx]++;
}