#include "internal.h"



static enum InstructionKind op_kind(const enum NodeKind kind) {
    switch (kind) {
        case Add: return IRK_Add;
        case Sub: return IRK_Sub;
        case Mul: return IRK_Mul;
        case Div: return IRK_Div;
        case Shl: return IRK_Shl;
        case Shr: return IRK_Shr;
        default: FAIL("複合代入に使えない演算です");
    }
}

// 複合代入の右辺。シフトのビット数は右辺の型のまま
static NodeIdx op_value(struct IR* self, const enum InstructionType ty, const NodeIdx op_idx) {
    const NodeIdx expr = self->nodes->right[op_idx];
    const enum NodeKind kind = self->nodes->kind[op_idx];
    if (ty == IRT_I8) {
        FAIL("charには`+=`や`++`を使えません");
    }
    if (kind == Shl || kind == Shr) {
        NodeIdx value;
        gen_natural(self, expr, &value);
        return value;
    }
    return gen_as(self, ty, expr);
}

// `name += value`
int gen_op_assign(struct IR* self, const NodeIdx name_idx, const NodeIdx op_idx) {
    const int slot = find_var(self->var_table, name_idx);
    if (slot < 0) {
        FAIL("未定義の変数です: %s", str_table_get(name_idx));
    }
    if (!IS_VAR_MUT(self->var_table->var_struct[slot])) {
        FAIL("`mut`ではないので再代入できません: %s", str_table_get(name_idx));
    }
    if (self->var_table->var_ptr[slot] != 0) {
        FAIL("ポインタの演算はできません: %s", str_table_get(name_idx));
    }
    const enum InstructionType ty = (enum InstructionType)VAR_MUT(self->var_table->var_struct[slot]);
    const uint32_t base = self->var_table->var_def_idx[slot];
    const NodeIdx value = op_value(self, ty, op_idx);
    const NodeIdx old = load(self, ty, base, 0);
    const NodeIdx result = binary(self, op_kind(self->nodes->kind[op_idx]), ty, old, value);
    emit(self, IRK_Store, ty, base, 0, result);
    return 0;
}

// `[ptr] += value`。`ptr`の式は一度だけ評価する
int gen_deref_op_assign(struct IR* self, const NodeIdx ptr_idx, const NodeIdx op_idx) {
    NodeIdx ptr;
    const uint32_t ptr_ty = gen_ptr_expr(self, ptr_idx, &ptr);
    if (PTR_DEPTH(ptr_ty) != 1) {
        FAIL("ポインタの演算はできません");
    }
    const enum InstructionType ty = PTR_BASE(ptr_ty);
    const NodeIdx value = op_value(self, ty, op_idx);
    const NodeIdx old = self->val_idx_count++;
    emit(self, IRK_LoadPtr, ty, old, ptr, 0);
    const NodeIdx result = binary(self, op_kind(self->nodes->kind[op_idx]), ty, old, value);
    emit(self, IRK_StorePtr, ty, ptr, 0, result);
    return 0;
}
