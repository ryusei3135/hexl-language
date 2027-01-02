#include "internal.h"
#include "asmgen.h"


static NodeIdx gen_scalar_or_ptr(struct IR* self, const enum InstructionType base,
    const uint32_t depth, const NodeIdx expr) {
    NodeIdx value;
    if (depth > 0) {
        gen_ptr_value(self, PTR_TY(base, depth), expr, &value);
        return value;
    }
    const char* ty_name = scalar_ty_name(base);
    const int name = push_str_table(ty_name, (uint32_t)strlen(ty_name));
    const int ty_idx = name < 0 ? -1 : push_nodes(self->nodes, TyName, (NodeIdx)name, UINT32_MAX);
    if (ty_idx < 0) {
        FAIL("メモリの確保に失敗しました");
    }
    if (gen_expr(self, (NodeIdx)ty_idx, expr, &value) < 0) {
        exit(1);
    }
    return value;
}

uint32_t gen_ptr_expr(struct IR*restrict self, const NodeIdx expr, NodeIdx*restrict out_value) {
    const struct Nodes* n = self->nodes;
    switch (n->kind[expr]) {
        case AddrOf: {
            const NodeIdx name = n->left[expr];
            const int slot = find_var(self->var_table, name);
            if (slot < 0) {
                FAIL("未定義の変数です: %s", str_table_get(name));
            }
            if (!IS_VAR_MUT(self->var_table->var_struct[slot])) {
                // `mut`以外の変数はレジスタに置くのでアドレスがない
                FAIL("`&`は`mut`の変数にだけ使えます: %s", str_table_get(name));
            }
            const uint32_t ptr_ty = self->var_table->var_ptr[slot];
            const NodeIdx val = self->val_idx_count++;
            emit(self, IRK_Addr, IRT_I64, val, self->var_table->var_def_idx[slot], 0);
            *out_value = val;
            return ptr_ty != 0 ? ptr_ty + PTR_TY(0, 1)
                : PTR_TY(VAR_MUT(self->var_table->var_struct[slot]), 1);
        }
        case Var: {
            const NodeIdx name = n->left[expr];
            const int slot = find_var(self->var_table, name);
            if (slot < 0) {
                FAIL("未定義の変数です: %s", str_table_get(name));
            }
            const uint32_t ptr_ty = self->var_table->var_ptr[slot];
            if (ptr_ty == 0) {
                FAIL("ポインタではありません: %s", str_table_get(name));
            }
            *out_value = IS_VAR_MUT(self->var_table->var_struct[slot])
                ? load(self, IRT_I64, self->var_table->var_def_idx[slot], 0)
                : self->var_table->var_def_idx[slot];
            return ptr_ty;
        }
        // `[pp]` (ポインタのポインタ)
        case Deref: {
            NodeIdx ptr;
            const uint32_t ptr_ty = gen_ptr_expr(self, n->left[expr], &ptr);
            if (PTR_DEPTH(ptr_ty) < 2) {
                FAIL("ポインタではありません");
            }
            const NodeIdx val = self->val_idx_count++;
            emit(self, IRK_LoadPtr, IRT_I64, val, ptr, 0);
            *out_value = val;
            return ptr_ty - PTR_TY(0, 1);
        }
        case CallExpr: {
            const struct Callee c = find_callee(self, expr, -1);
            const int caller = self->instance;
            self->instance = c.instance;
            const uint32_t ptr_ty = ptr_ty_of(self, c.ret_ty_idx);
            self->instance = caller;
            if (ptr_ty == 0) {
                FAIL("戻り値がポインタではありません: %s", str_table_get(c.name_idx));
            }
            *out_value = gen_call_ir(self, expr, &c, 0);
            return ptr_ty;
        }
        default:
            FAIL("ポインタの値が必要です(ポインタの演算はできません)");
    }
}

void gen_ptr_value(struct IR*restrict self, const uint32_t want, const NodeIdx expr,
    NodeIdx*restrict out_value) {
    if (gen_ptr_expr(self, expr, out_value) != want) {
        FAIL("ポインタの型が違います");
    }
}

int gen_ptr_def(struct IR* self, const NodeIdx name_idx, const uint32_t ptr_ty, const NodeIdx value_idx) {
    NodeIdx value;
    gen_ptr_value(self, ptr_ty, value_idx, &value);
    if (push_var_info(self->var_table, name_idx, value) == ErrMemAllocFailed) {
        return ErrMemAllocFailed;
    }
    self->var_table->var_ptr[self->var_table->len - 1] = ptr_ty;
    return 0;
}

int gen_deref(struct IR*restrict self, const NodeIdx ty_idx, const NodeIdx node_idx,
    NodeIdx*restrict out_value) {
    NodeIdx ptr;
    const uint32_t ptr_ty = gen_ptr_expr(self, self->nodes->left[node_idx], &ptr);
    if (PTR_DEPTH(ptr_ty) != 1) {
        FAIL("`[..]`の結果がポインタです。値が必要です");
    }
    const enum InstructionType ty = scalar_ty(self, ty_idx);
    if (resolve_ty_byte(resolve_ty_opsize(ty)) > resolve_ty_byte(resolve_ty_opsize(PTR_BASE(ptr_ty)))) {
        FAIL("ポインタの指す型のサイズが合いません");
    }
    const NodeIdx val = self->val_idx_count++;
    emit(self, IRK_LoadPtr, ty, val, ptr, 0);
    *out_value = val;
    return 0;
}

int gen_deref_assign(struct IR* self, const NodeIdx ptr_idx, const NodeIdx value_idx) {
    NodeIdx ptr;
    const uint32_t ptr_ty = gen_ptr_expr(self, ptr_idx, &ptr);
    const uint32_t depth = PTR_DEPTH(ptr_ty) - 1;
    const NodeIdx value = gen_scalar_or_ptr(self, PTR_BASE(ptr_ty), depth, value_idx);
    emit(self, IRK_StorePtr, depth > 0 ? IRT_I64 : PTR_BASE(ptr_ty), ptr, 0, value);
    return 0;
}

int gen_mut_def(struct IR* self, const NodeIdx name_idx, const NodeIdx ty_idx, const NodeIdx value_idx) {
    const NodeIdx inner = value_ty(self, ty_idx);
    const uint32_t ptr_ty = ptr_ty_of(self, inner);
    const enum InstructionType ty = reg_ty(self, inner);
    NodeIdx value;
    if (ptr_ty != 0) {
        gen_ptr_value(self, ptr_ty, value_idx, &value);
    } else if (gen_expr(self, inner, value_idx, &value) < 0) {
        exit(1);
    }
    const uint32_t base = alloc_object(self, 8);
    emit(self, IRK_Store, ty, base, 0, value);
    if (push_var_info(self->var_table, name_idx, base) == ErrMemAllocFailed) {
        return ErrMemAllocFailed;
    }
    self->var_table->var_struct[self->var_table->len - 1] = VAR_MUT(ty);
    self->var_table->var_ptr[self->var_table->len - 1] = ptr_ty;
    return 0;
}

int gen_mut_load(struct IR*restrict self, const NodeIdx ty_idx, const int slot,
    NodeIdx*restrict out_value) {
    const enum InstructionType declared = (enum InstructionType)VAR_MUT(self->var_table->var_struct[slot]);
    const enum InstructionType ty = scalar_ty(self, ty_idx);
    if (resolve_ty_byte(resolve_ty_opsize(ty)) > resolve_ty_byte(resolve_ty_opsize(declared))) {
        FAIL("型のサイズが合いません: %s", str_table_get(self->var_table->var_name_idx[slot]));
    }
    *out_value = load(self, ty, self->var_table->var_def_idx[slot], 0);
    return 0;
}

int gen_assign(struct IR* self, const NodeIdx name_idx, const NodeIdx value_idx) {
    const int slot = find_var(self->var_table, name_idx);
    if (slot < 0) {
        FAIL("未定義の変数です: %s", str_table_get(name_idx));
    }
    if (!IS_VAR_MUT(self->var_table->var_struct[slot])) {
        FAIL("`mut`ではないので再代入できません: %s", str_table_get(name_idx));
    }
    const enum InstructionType ty = (enum InstructionType)VAR_MUT(self->var_table->var_struct[slot]);
    const uint32_t base = self->var_table->var_def_idx[slot];

    const uint32_t ptr_ty = self->var_table->var_ptr[slot];
    const NodeIdx value = gen_scalar_or_ptr(self,
        ptr_ty != 0 ? PTR_BASE(ptr_ty) : ty, PTR_DEPTH(ptr_ty), value_idx);
    emit(self, IRK_Store, ty, base, 0, value);
    return 0;
}
