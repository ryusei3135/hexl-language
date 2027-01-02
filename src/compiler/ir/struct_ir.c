/* IR構築の共通処理 */

#include "struct_ir/internal.h"


void emit(struct IR* self, const enum InstructionKind k, const enum InstructionType t,
    const NodeIdx val, const NodeIdx l, const NodeIdx r) {
    if (push_ssa_ir(&self->ssa, k, t, val, l, r) < 0) {
        FAIL("IR命令の追加に失敗しました");
    }
}

// スタックにオブジェクトの場所を確保してbaseを返す
uint32_t alloc_object(struct IR* self, const uint32_t size) {
    self->count_stack_size = ((self->count_stack_size + 7u) & ~7u) + ((size + 7u) & ~7u);
    return self->count_stack_size;
}

// `[型]`の外側を外し、ジェネリックは型引数に置き換える
NodeIdx value_ty(const struct IR* self, NodeIdx ty_idx) {
    if (self->nodes->kind[ty_idx] == MemStack) {
        ty_idx = self->nodes->left[ty_idx];
    }
    return subst_ty(self, ty_idx);
}

enum InstructionType scalar_ty(const struct IR* self, NodeIdx ty_idx) {
    ty_idx = value_ty(self, ty_idx);
    enum InstructionType ty;
    if (self->nodes->kind[ty_idx] != TyName ||
        resolve_ty_name(self->nodes->left[ty_idx], &ty) == -1) {
        FAIL("ここで使える型は整数の型だけです");
    }
    return ty;
}

NodeIdx load(struct IR* self, const enum InstructionType ty, const uint32_t base, const uint32_t offset) {
    const NodeIdx val = self->val_idx_count++;
    emit(self, IRK_Load, ty, val, base, offset);
    return val;
}

// 型ノードがポインタ(`int*`)ならその型、違えば 0
uint32_t ptr_ty_of(const struct IR* self, NodeIdx ty_idx) {
    ty_idx = value_ty(self, ty_idx);
    if (self->nodes->kind[ty_idx] != Ptr) {
        return 0;
    }
    const enum InstructionType base = scalar_ty(self, self->nodes->left[ty_idx]);
    return PTR_TY(base, self->nodes->right[ty_idx]);
}

// レジスタに載せる型。ポインタは64bit
enum InstructionType reg_ty(const struct IR* self, const NodeIdx ty_idx) {
    return ptr_ty_of(self, ty_idx) != 0 ? IRT_I64 : scalar_ty(self, ty_idx);
}

// 引数の木を左から順に並べる
void collect(const struct Nodes*restrict n, const NodeIdx idx, NodeIdx*restrict out, int*restrict len) {
    if (n->kind[idx] == ParamBranch) {
        collect(n, n->left[idx], out, len);
        collect(n, n->right[idx], out, len);
    } else if (n->kind[idx] == Param) {
        if (*len >= MAX_ARGS) {
            FAIL("引数は%d個までです", MAX_ARGS);
        }
        out[(*len)++] = idx;
    }
}
// 引数と戻り値の型を、呼び出される側の型引数(`instance`)で読む
void read_signature(struct IR*restrict self, struct Callee*restrict c, const uint32_t func_idx, const int instance) {
    const struct Nodes* n = self->nodes;
    const int caller = self->instance;
    self->instance = instance;
    c->func_idx = func_idx;
    c->instance = instance;
    c->is_inline = is_inline_ty(n, self->func_nodes->ret_ty_idx[func_idx], NULL);
    c->ret_ty_idx = self->func_nodes->ret_ty_idx[func_idx];
    while (n->kind[c->ret_ty_idx] == PubTy || n->kind[c->ret_ty_idx] == ModifierTy) {
        c->ret_ty_idx = n->left[c->ret_ty_idx];
    }
    c->ret_ty_idx = value_ty(self, c->ret_ty_idx);
    collect(n, self->func_nodes->param_idx[func_idx], c->params, &c->params_len);
    for (int p = 0; p < c->params_len; p++) {
        c->param_tys[p] = value_ty(self, n->right[c->params[p]]);
    }
    c->has_self = c->params_len > 0 && n->kind[c->param_tys[0]] == NullTy;
    c->ret_struct = resolve_struct_ty(self, c->ret_ty_idx);
    self->instance = caller;
}
