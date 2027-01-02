#include "internal.h"


// `natural_ty`の戻り値。数値や比較の結果など、相手の型に合わせられる
#define TY_ANY (-1)
// intとi64などが混ざっている
#define TY_MIXED (-2)
// 32bitを超える数値。64bitの型(i64, u64, isize, usize)に合わせられる
#define TY_BIG (-3)

static NodeIdx ty_node_of(struct IR* self, const enum InstructionType ty) {
    const char* ty_name = scalar_ty_name(ty);
    const int name = push_str_table(ty_name, (uint32_t)strlen(ty_name));
    const int ty_idx = name < 0 ? -1 : push_nodes(self->nodes, TyName, (NodeIdx)name, UINT32_MAX);
    if (ty_idx < 0) {
        FAIL("メモリの確保に失敗しました");
    }
    return (NodeIdx)ty_idx;
}

static int def_ty(const struct IR* self, const NodeIdx val) {
    const struct Instructions* ir = &self->ssa;
    for (uint32_t i = 0; i < ir->ir_len; i++) {
        if (ir->val_idx[i] != val) {
            continue;
        }
        switch (ir->kinds[i]) {
            case IRK_Mem:
                return def_ty(self, ir->right_idx[i]);
            case IRK_Mov: case IRK_Add: case IRK_Sub: case IRK_Mul: case IRK_Div:
            case IRK_Shl: case IRK_Shr:
            case IRK_Eq: case IRK_Lt: case IRK_Gt: case IRK_Le: case IRK_Ge:
            case IRK_Ne: case IRK_Mod:
            case IRK_Load: case IRK_LoadPtr: case IRK_Call:
                return ir->types[i];
            default:
                break;
        }
    }
    return TY_ANY;
}

static uint32_t natural_ptr(struct IR* self, const NodeIdx expr) {
    const struct Nodes* n = self->nodes;
    switch (n->kind[expr]) {
        case Var: {
            const int slot = find_var(self->var_table, n->left[expr]);
            return slot < 0 ? 0 : self->var_table->var_ptr[slot];
        }
        case AddrOf: {
            const int slot = find_var(self->var_table, n->left[expr]);
            if (slot < 0 || !IS_VAR_MUT(self->var_table->var_struct[slot])) {
                return 0;
            }
            const uint32_t ptr_ty = self->var_table->var_ptr[slot];
            return ptr_ty != 0 ? ptr_ty + PTR_TY(0, 1)
                : PTR_TY(VAR_MUT(self->var_table->var_struct[slot]), 1);
        }
        case Deref: {
            const uint32_t ptr_ty = natural_ptr(self, n->left[expr]);
            return PTR_DEPTH(ptr_ty) < 2 ? 0 : ptr_ty - PTR_TY(0, 1);
        }
        case CallExpr: {
            const struct Callee c = find_callee(self, expr, -1);
            const int caller = self->instance;
            self->instance = c.instance;
            const uint32_t ptr_ty = ptr_ty_of(self, c.ret_ty_idx);
            self->instance = caller;
            return ptr_ty;
        }
        default:
            return 0;
    }
}

int natural_ty(struct IR* self, const NodeIdx expr) {
    const struct Nodes* n = self->nodes;
    switch (n->kind[expr]) {
        case NumLiteral: {
            const long long v = strtoll(str_table_get(n->left[expr]), NULL, 10);
            return v < INT32_MIN || v > INT32_MAX ? TY_BIG : TY_ANY;
        }
        case Var: {
            const int slot = find_var(self->var_table, n->left[expr]);
            if (slot < 0 || self->var_table->var_ptr[slot] != 0) {
                return TY_ANY;
            }
            const int kind = self->var_table->var_struct[slot];
            if (IS_VAR_MUT(kind)) {
                return VAR_MUT(kind);
            }
            if (kind == -2) {
                return scalar_ty(self, inline_var_ty(self->var_table->var_def_idx[slot]));
            }
            return kind >= 0 ? TY_ANY : def_ty(self, self->var_table->var_def_idx[slot]);
        }
        case Deref: {
            const uint32_t ptr_ty = natural_ptr(self, n->left[expr]);
            return PTR_DEPTH(ptr_ty) == 1 ? (int)PTR_BASE(ptr_ty) : TY_ANY;
        }
        case FieldGet: {
            const int slot = find_var(self->var_table, n->left[expr]);
            if (slot < 0 || self->var_table->var_struct[slot] < 0) {
                return TY_ANY;
            }
            const int def = self->var_table->var_struct[slot];
            const int f = find_field(self, def, n->right[expr]);
            return scalar_ty(self, self->struct_def_node->fields[def][f].ty_idx);
        }
        case CallExpr: {
            const struct Callee c = find_callee(self, expr, -1);
            if (c.ret_struct >= 0 || n->kind[c.ret_ty_idx] == NullTy) {
                return TY_ANY;
            }
            const int caller = self->instance;
            self->instance = c.instance;
            const int ty = ptr_ty_of(self, c.ret_ty_idx) != 0
                ? TY_ANY : (int)scalar_ty(self, c.ret_ty_idx);
            self->instance = caller;
            return ty;
        }
        case Add: case Sub: case Mul: case Div: case Mod:
            return unify_ty(natural_ty(self, n->left[expr]), natural_ty(self, n->right[expr]));
        case Shl: case Shr:
            return natural_ty(self, n->left[expr]);
        default:
            return TY_ANY;
    }
}

int is_char_ty(const struct Nodes* n, const NodeIdx ty_idx) {
    return n->kind[ty_idx] == TyName && strcmp(str_table_get(n->left[ty_idx]), "char") == 0;
}

int unify_ty(const int a, const int b) {
    if (a == TY_ANY) return b;
    if (b == TY_ANY) return a;
    if (a == TY_BIG && (b == IRT_I64 || b == IRT_U64)) return b;
    if (b == TY_BIG && (a == IRT_I64 || a == IRT_U64)) return a;
    return a == b ? a : TY_MIXED;
}

NodeIdx gen_as(struct IR* self, const enum InstructionType ty, const NodeIdx expr) {
    NodeIdx value;
    if (gen_expr(self, ty_node_of(self, ty), expr, &value) < 0) {
        exit(1);
    }
    return value;
}

enum InstructionType operand_ty(const int ty) {
    if (ty == TY_MIXED) {
        FAIL("型の違う値は一緒に使えません(型をそろえてください)");
    }
    if (ty == TY_BIG) {
        return IRT_I64;
    }
    return ty == TY_ANY ? IRT_I32 : (enum InstructionType)ty;
}

int gen_natural(struct IR* self, const NodeIdx expr, NodeIdx* out_value) {
    *out_value = gen_as(self, operand_ty(natural_ty(self, expr)), expr);
    return 0;
}

NodeIdx number(struct IR* self, const enum InstructionType ty, const char* text) {
    const int str = push_str_table(text, (uint32_t)strlen(text));
    if (str < 0) {
        FAIL("メモリの確保に失敗しました");
    }
    const NodeIdx val = self->val_idx_count++;
    emit(self, IRK_Mov, ty, val, (NodeIdx)str, UINT32_MAX);
    return val;
}

NodeIdx binary(struct IR* self, const enum InstructionKind k, const enum InstructionType ty,
    const NodeIdx left, const NodeIdx right) {
    const NodeIdx val = self->val_idx_count++;
    emit(self, k, ty, val, left, right);
    return val;
}

// charの比較は8bitで行うので、数値もcharに収まる必要がある
void check_char_literal(const struct IR* self, const NodeIdx expr) {
    const struct Nodes* n = self->nodes;
    if (n->kind[expr] == NumLiteral) {
        const long long v = strtoll(str_table_get(n->left[expr]), NULL, 10);
        if (v < INT8_MIN || v > INT8_MAX) {
            FAIL("charの範囲を超える数値とは比べられません: %lld", v);
        }
    }
}

int gen_compare(struct IR*restrict self, const NodeIdx ty_idx, const NodeIdx node_idx,
    NodeIdx*restrict out_value) {
    const struct Nodes* n = self->nodes;
    const enum NodeKind kind = n->kind[node_idx];
    const NodeIdx left = n->left[node_idx];
    const NodeIdx right = n->right[node_idx];
    const enum InstructionType ty = operand_ty(
        unify_ty(natural_ty(self, left), natural_ty(self, right)));
    if (ty == IRT_I8) {
        check_char_literal(self, left);
        check_char_literal(self, right);
    }
    const NodeIdx l = gen_as(self, ty, left);
    const NodeIdx r = gen_as(self, ty, right);
    const enum InstructionKind k = kind == Eq ? IRK_Eq : kind == Ne ? IRK_Ne : kind == Lt ? IRK_Lt
        : kind == Gt ? IRK_Gt : kind == Le ? IRK_Le : IRK_Ge;
    *out_value = binary(self, k, scalar_ty(self, ty_idx), l, r);
    return 0;
}

int gen_not(struct IR*restrict self, const NodeIdx ty_idx, const NodeIdx node_idx,
    NodeIdx*restrict out_value) {
    // `!x` は `x == 0`
    const NodeIdx operand = self->nodes->left[node_idx];
    const enum InstructionType ty = operand_ty(natural_ty(self, operand));
    const NodeIdx value = gen_as(self, ty, operand);
    const NodeIdx zero = number(self, ty, "0");
    *out_value = binary(self, IRK_Eq, scalar_ty(self, ty_idx), value, zero);
    return 0;
}

static void jump_if_zero(struct IR* self, const NodeIdx expr, const uint32_t id, const uint32_t scope) {
    NodeIdx value;
    gen_natural(self, expr, &value);
    emit(self, IRK_JmpIf, IRT_I32, value, id, scope);
}

int gen_logical(struct IR*restrict self, const NodeIdx ty_idx, const NodeIdx node_idx,
    NodeIdx*restrict out_value) {
    const struct Nodes* n = self->nodes;
    const int is_and = n->kind[node_idx] == LogAnd;
    const NodeIdx left = n->left[node_idx];
    const NodeIdx right = n->right[node_idx];
    const enum InstructionType ty = scalar_ty(self, ty_idx);
    // `&&` `||`。右辺を飛び越えられるように、結果はスタックに置く
    const uint32_t result = alloc_object(self, 8);
    // 書いたラベルや他の演算と重ならない番号
    const uint32_t scope = label_scope_count++;
    enum { L_END, L_RIGHT, L_FALSE };

    // 飛び先で使う場所は、飛ぶ前に一度書いておく
    emit(self, IRK_Store, ty, result, 0, number(self, ty, is_and ? "0" : "1"));
    if (is_and) {
        jump_if_zero(self, left, L_END, scope);
        jump_if_zero(self, right, L_END, scope);
        emit(self, IRK_Store, ty, result, 0, number(self, ty, "1"));
    } else {
        jump_if_zero(self, left, L_RIGHT, scope);
        emit(self, IRK_Jmp, IRT_I32, UINT32_MAX, L_END, scope);
        emit(self, IRK_Label, IRT_I32, UINT32_MAX, L_RIGHT, scope);
        jump_if_zero(self, right, L_FALSE, scope);
        emit(self, IRK_Jmp, IRT_I32, UINT32_MAX, L_END, scope);
        emit(self, IRK_Label, IRT_I32, UINT32_MAX, L_FALSE, scope);
        emit(self, IRK_Store, ty, result, 0, number(self, ty, "0"));
    }
    emit(self, IRK_Label, IRT_I32, UINT32_MAX, L_END, scope);
    *out_value = load(self, ty, result, 0);
    return 0;
}
