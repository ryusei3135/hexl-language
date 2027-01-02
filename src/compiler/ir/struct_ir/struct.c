#include "internal.h"


const char* struct_name(const struct IR* self, const int def) {
    return str_table_get(self->struct_def_node->name_idx[def]);
}

int find_field(const struct IR* self, const int def, const NodeIdx name_idx) {
    const struct StructDefNodes* sn = self->struct_def_node;
    for (NodeIdx i = 0; i < sn->field_len[def]; i++) {
        if (strcmp(str_table_get(sn->fields[def][i].name_idx), str_table_get(name_idx)) == 0) {
            return i;
        }
    }
    FAIL("%s にフィールドがありません: %s", struct_name(self, def), str_table_get(name_idx));
}

int gen_field_get(struct IR*restrict self, const NodeIdx ty_idx, const NodeIdx node_idx,
    NodeIdx*restrict out_value) {
    const NodeIdx obj = self->nodes->left[node_idx];
    const int slot = find_var(self->var_table, obj);
    if (slot < 0 || self->var_table->var_struct[slot] < 0) {
        FAIL("構造体の変数ではありません: %s", str_table_get(obj));
    }
    const int def = self->var_table->var_struct[slot];
    const int f = find_field(self, def, self->nodes->right[node_idx]);
    const struct StructField* field = &self->struct_def_node->fields[def][f];
    const enum InstructionType ty = scalar_ty(self, field->ty_idx);
    if (ty != scalar_ty(self, ty_idx)) {
        FAIL("フィールドの型が式の型と違います: %s", str_table_get(field->name_idx));
    }
    *out_value = load(self, ty, self->var_table->var_def_idx[slot], field->offset);
    return 0;
}

int has_ret(const struct IR* self, const NodeIdx scope) {
    const struct Nodes* n = self->nodes;
    if (n->kind[scope] != ScopeNode) {
        return 0;
    }
    for (NodeIdx i = n->left[scope]; i < n->left[scope] + n->right[scope]; i++) {
        const NodeIdx stmt = self->scopes->idxs[i];
        if (n->kind[stmt] == DefAllVar && n->kind[n->right[n->left[stmt]]] == RetTy) {
            return 1;
        }
        if (n->kind[stmt] == ParamBranch &&
            (has_ret(self, n->left[stmt]) || has_ret(self, n->right[stmt]))) {
            return 1;
        }
    }
    return 0;
}

void copy_struct(struct IR* self, const int def, const uint32_t src, const uint32_t dest) {
    const struct StructField* fields = self->struct_def_node->fields[def];
    for (uint32_t f = 0; f < self->struct_def_node->field_len[def]; f++) {
        const enum InstructionType ty = scalar_ty(self, fields[f].ty_idx);
        emit(self, IRK_Store, ty, dest, fields[f].offset, load(self, ty, src, fields[f].offset));
    }
}

// `ret`がなく`self`を返すメソッドは、戻り値の領域に`self`をコピーする
void gen_self_return(struct IR* self, const uint32_t self_base) {
    copy_struct(self, self->ret_struct, self_base, self->sret_slot | IR_INDIRECT);
}

static void gen_struct_value(struct IR* self, const int def, const NodeIdx expr, const uint32_t dest) {
    const struct Nodes* n = self->nodes;
    const struct StructField* fields = self->struct_def_node->fields[def];
    const int field_len = self->struct_def_node->field_len[def];
    NodeIdx values[MAX_FIELDS];

    switch (n->kind[expr]) {
        case StructLit: {
            if (n->right[expr] != UINT32_MAX && resolve_struct_ty(self, n->right[expr]) != def) {
                FAIL("構造体の型が違います: %s", struct_name(self, def));
            }
            // 型引数の具体化で配列が増えても、フィールドの配列は動かない
            const NodeIdx list = n->left[expr];
            int done[MAX_FIELDS] = {0};
            for (NodeIdx i = 0; i < n->right[list]; i++) {
                const NodeIdx init = self->scopes->idxs[n->left[list] + i];
                const int f = find_field(self, def, n->left[init]);
                const struct StructField* field = &fields[f];
                if (done[f]) {
                    FAIL("フィールドが2回指定されています: %s", str_table_get(field->name_idx));
                }
                done[f] = 1;
                if (gen_expr(self, field->ty_idx, n->right[init], &values[f]) < 0) {
                    exit(1);
                }
            }
            for (int f = 0; f < field_len; f++) {
                if (!done[f]) {
                    FAIL("フィールドが指定されていません: %s", str_table_get(fields[f].name_idx));
                }
            }
            break;
        }
        case Var: {
            const int slot = find_var(self->var_table, n->left[expr]);
            if (slot < 0 || self->var_table->var_struct[slot] != def) {
                FAIL("構造体の型が違います: %s", str_table_get(n->left[expr]));
            }
            const uint32_t src = self->var_table->var_def_idx[slot];
            for (int f = 0; f < field_len; f++) {
                values[f] = load(self, scalar_ty(self, fields[f].ty_idx), src, fields[f].offset);
            }
            break;
        }
        case CallExpr: {
            const struct Callee c = find_callee(self, expr, def);
            if (c.ret_struct != def) {
                FAIL("戻り値の構造体の型が違います: %s", str_table_get(c.name_idx));
            }
            gen_call_ir(self, expr, &c, dest);
            return;
        }
        default:
            FAIL("構造体 %s の値が必要です", struct_name(self, def));
    }

    for (int f = 0; f < field_len; f++) {
        emit(self, IRK_Store, scalar_ty(self, fields[f].ty_idx), dest, fields[f].offset, values[f]);
    }
}

static int gen_infer_def(struct IR* self, const NodeIdx name_idx, const NodeIdx call_idx) {
    const struct Callee c = find_callee(self, call_idx, -1);
    if (c.ret_struct >= 0) {
        const uint32_t base = alloc_object(self, self->struct_def_node->size[c.ret_struct]);
        gen_call_ir(self, call_idx, &c, base);
        return push_struct_var(self->var_table, name_idx, c.ret_struct, base) == ErrMemAllocFailed
            ? ErrMemAllocFailed : 1;
    }
    if (self->nodes->kind[c.ret_ty_idx] == NullTy) {
        FAIL("戻り値がないので型を推論できません: %s", str_table_get(c.name_idx));
    }
    const NodeIdx value = gen_call_ir(self, call_idx, &c, 0);
    if (push_var_info(self->var_table, name_idx, value) == ErrMemAllocFailed) {
        return ErrMemAllocFailed;
    }
    self->var_table->var_ptr[self->var_table->len - 1] = ptr_ty_of(self, c.ret_ty_idx);
    return 1;
}

int gen_struct_def(struct IR* self, const NodeIdx def_var_idx, const NodeIdx value_idx) {
    const struct Nodes* n = self->nodes;
    const NodeIdx ty_idx = n->right[def_var_idx];

    if (n->kind[ty_idx] == InferTy) {
        return gen_infer_def(self, n->left[def_var_idx], value_idx);
    }

    if (n->kind[ty_idx] == RetTy) {
        // `Self*`のメソッドが返せるのは`self`だけ
        if (self->self_ref_base != UINT32_MAX) {
            const int slot = n->kind[value_idx] == Var
                ? find_var(self->var_table, n->left[value_idx]) : -1;
            if (slot < 0 || self->var_table->var_def_idx[slot] != self->self_ref_base) {
                FAIL("`Self*`を返すメソッドの`ret`には`self`だけを書けます");
            }
        }
        // inline展開中は、呼び出し元が用意した場所に直接書き込む
        if (inline_ctx != NULL && inline_ctx->ret_struct >= 0) {
            gen_struct_value(self, inline_ctx->ret_struct, value_idx, inline_ctx->dest);
            inline_ctx->returned = 1;
            return 1;
        }
        if (self->ret_struct < 0) {
            if (n->kind[value_idx] == StructLit) {
                FAIL("`ret {}`は構造体を返す関数でだけ使えます");
            }
            return 0;
        }
        gen_struct_value(self, self->ret_struct, value_idx, self->sret_slot | IR_INDIRECT);
        emit(self, IRK_END_FUNC, IRT_FUNC, UINT32_MAX, 0, 0);
        return 1;
    }

    const int def = resolve_struct_ty(self, ty_idx);
    if (def < 0) {
        return 0;
    }
    const uint32_t base = alloc_object(self, self->struct_def_node->size[def]);
    gen_struct_value(self, def, value_idx, base);
    if (push_struct_var(self->var_table, n->left[def_var_idx], def, base) == ErrMemAllocFailed) {
        return ErrMemAllocFailed;
    }
    return 1;
}
