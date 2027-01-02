#include "internal.h"


int gen_params(struct IR* self, const uint32_t func_idx, const NodeIdx ret_ty_idx) {
    const struct Nodes* n = self->nodes;
    NodeIdx params[MAX_ARGS];
    int len = 0;
    collect(n, self->func_nodes->param_idx[func_idx], params, &len);

    self->ret_struct = resolve_struct_ty(self, ret_ty_idx);
    const int hidden = self->ret_struct >= 0;
    if (len + hidden > MAX_ARGS) {
        FAIL("引数は%d個までです", MAX_ARGS);
    }

    // レジスタが壊れる前に、すべての引数をスタックに保存する
    uint32_t slots[MAX_ARGS];
    for (int i = 0; i < len + hidden; i++) {
        slots[i] = alloc_object(self, 8);
        emit(self, IRK_Param, IRT_I64, UINT32_MAX, slots[i], (NodeIdx)i);
    }
    if (hidden) {
        self->sret_slot = slots[0];
    }

    for (int i = 0; i < len; i++) {
        const NodeIdx name = n->left[params[i]];
        const NodeIdx ty_idx = n->right[params[i]];
        int r;
        if (n->kind[ty_idx] == NullTy) {
            // self: メソッド名の `.` より前が構造体の名前
            const char* func = str_table_get(self->func_nodes->func_name_idx[func_idx]);
            char owner[256];
            snprintf(owner, sizeof(owner), "%.*s", (int)strcspn(func, "."), func);
            const int owner_name = push_str_table(owner, (uint32_t)strlen(owner));
            if (owner_name < 0) {
                return ErrMemAllocFailed;
            }
            const int def = self->instance >= 0
                ? self->instances[self->instance].struct_idx
                : find_struct(self->struct_def_node, (NodeIdx)owner_name);
            r = push_struct_var(self->var_table, name, def, slots[i + hidden] | IR_INDIRECT);
        } else {
            const NodeIdx val = load(self, reg_ty(self, ty_idx), slots[i + hidden], 0);
            r = push_var_info(self->var_table, name, val);
            if (r != ErrMemAllocFailed) {
                self->var_table->var_ptr[self->var_table->len - 1] = ptr_ty_of(self, ty_idx);
            }
        }
        if (r == ErrMemAllocFailed) {
            return ErrMemAllocFailed;
        }
    }
    return 0;
}