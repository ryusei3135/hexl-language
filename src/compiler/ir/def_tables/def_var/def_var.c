#include "def_var.h"


int init_var_table(struct VarTable* self) {
    self->var_def_idx = MALLOC_NODE_IDX;
    self->var_name_idx = MALLOC_NODE_IDX;
    self->var_struct = malloc(sizeof(*self->var_struct) * INIT_MALLOC_MEM_LEN);
    self->var_ptr = malloc(sizeof(*self->var_ptr) * INIT_MALLOC_MEM_LEN);
    if (self->var_def_idx == NULL || self->var_name_idx == NULL || self->var_struct == NULL ||
        self->var_ptr == NULL) {
        free(self->var_ptr);
        free(self->var_struct);
        free(self->var_def_idx);
        free(self->var_name_idx);
        return ErrMemAllocFailed;
    }
    self->cap = INIT_MALLOC_MEM_LEN;
    self->len = 0;
    return 0;
}

void del_var_table(struct VarTable* self) {
    free(self->var_def_idx);
    free(self->var_name_idx);
    free(self->var_struct);
    free(self->var_ptr);
    self->cap = 0;
    self->len = 0;
}

// 変数の情報を代入
int push_var_info(struct VarTable* self, const NodeIdx name_idx, const NodeIdx def_idx) {
    if (self->cap <= self->len) {
        const uint32_t new_cap = self->cap + INIT_MALLOC_MEM_LEN;

        REALLOC_NODE_IDX(tmp_var_def, self->var_def_idx);
        if (tmp_var_def == NULL) {
            return ErrMemAllocFailed;
        }
        REALLOC_NODE_IDX(tmp_var_idx, self->var_name_idx);
        if (tmp_var_idx == NULL) {
            free(tmp_var_def);
            return ErrMemAllocFailed;
        }

        int* tmp_struct =
            realloc(self->var_struct, sizeof(*tmp_struct) * (size_t)new_cap);
        if (tmp_struct == NULL) {
            return ErrMemAllocFailed;
        }

        self->var_struct = tmp_struct;
        uint32_t* tmp_ptr =
            realloc(self->var_ptr, sizeof(*tmp_ptr) * (size_t)new_cap);
        if (tmp_ptr == NULL) {
            return ErrMemAllocFailed;
        }
        self->var_ptr = tmp_ptr;
        self->var_def_idx = tmp_var_def;
        self->var_name_idx = tmp_var_idx;
        self->cap = new_cap;
    }

    self->var_def_idx[self->len] = def_idx;
    self->var_name_idx[self->len] = name_idx;
    self->var_struct[self->len] = -1;
    self->var_ptr[self->len] = 0;
    self->len++;
    return 0;
}

int push_struct_var(struct VarTable* self, const NodeIdx name_idx,
    const int def, const uint32_t base) {
    const int r = push_var_info(self, name_idx, base);
    if (r == 0) {
        self->var_struct[self->len - 1] = def;
    }
    return r;
}
