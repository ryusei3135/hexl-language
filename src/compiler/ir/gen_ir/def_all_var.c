#include "gen_ir.h"


struct InlineVar* inline_vars = NULL;
uint32_t inline_vars_len = 0;

uint32_t label_scope = 0;
uint32_t label_scope_count = 0;

// 型が`mut:`なら1。`inner`には`mut:`を外した型を入れる
static int is_mut_ty(const struct Nodes*restrict n, const NodeIdx ty_idx, NodeIdx*restrict inner) {
    if (n->kind[ty_idx] != ModifierTy || n->right[ty_idx] == UINT32_MAX ||
        strcmp(str_table_get(n->right[ty_idx]), "mut") != 0) {
        return 0;
    }
    *inner = n->left[ty_idx];
    return 1;
}

static int define_inline_var(struct IR* self, const NodeIdx name_idx,
    const NodeIdx ty_idx, const NodeIdx value_idx) {
    const struct Nodes* nodes = self->nodes;
    enum InstructionType ty;
    if (nodes->kind[ty_idx] == Generic ? 0 :
        nodes->kind[ty_idx] != TyName || resolve_ty_name(nodes->left[ty_idx], &ty) == -1) {
        LOG_ERR("inline変数に使えない型です: %s", str_table_get(name_idx));
        return -1;
    }

    struct InlineVar* tmp = realloc(inline_vars, sizeof(*tmp) * (size_t)(inline_vars_len + 1));
    if (tmp == NULL) {
        return ErrMemAllocFailed;
    }
    inline_vars = tmp;
    struct InlineVar* var = &inline_vars[inline_vars_len];
    var->ty_idx = subst_ty(self, ty_idx);
    var->value_idx = value_idx;
    if (init_var_table(&var->scope) == ErrMemAllocFailed) {
        return ErrMemAllocFailed;
    }
    const struct VarTable* vars = self->var_table;
    for (uint32_t i = 0; i < vars->len; i++) {
        if (push_var_info(&var->scope, vars->var_name_idx[i], vars->var_def_idx[i]) == ErrMemAllocFailed) {
            return ErrMemAllocFailed;
        }
        var->scope.var_struct[i] = vars->var_struct[i];
        var->scope.var_ptr[i] = vars->var_ptr[i];
    }

    if (push_var_info(self->var_table, name_idx, inline_vars_len) == ErrMemAllocFailed) {
        return ErrMemAllocFailed;
    }
    self->var_table->var_struct[self->var_table->len - 1] = VAR_INLINE;
    inline_vars_len++;
    return 0;
}

// 戻り値の型が整数ならその型、それ以外は`int`
static NodeIdx block_var_ty(struct IR* self, NodeIdx ty_idx) {
    if (self->nodes->kind[ty_idx] == MemStack) {
        ty_idx = self->nodes->left[ty_idx];
    }
    ty_idx = subst_ty(self, ty_idx);
    if (self->nodes->kind[ty_idx] == TyName) {
        const char* name = str_table_get(self->nodes->left[ty_idx]);
        if (strcmp(name, "char") == 0 || strcmp(name, "int") == 0 || strcmp(name, "i64") == 0) {
            return ty_idx;
        }
    }
    const int int_name = push_str_table("int", 3);
    if (int_name < 0) {
        return UINT32_MAX;
    }
    return (NodeIdx)push_nodes(self->nodes, TyName, (NodeIdx)int_name, UINT32_MAX);
}

int resolve_def_all_var(
    struct IR*restrict self, 
    const struct Nodes* nodes,
    const NodeIdx stmt_idx,
    const NodeIdx ret_ty_idx,
    NodeIdx*restrict result,
    int*restrict break_loop
) {
    const NodeIdx def_var_idx = nodes->left[stmt_idx];
    if (def_var_idx >= (NodeIdx)nodes->node_len ||
        nodes->kind[def_var_idx] != DefVar) {
        LOG_ERR("変数定義ノードが不正です: %u", def_var_idx);
        return ErrOutOfRange;
    }

    const NodeIdx ty_idx = nodes->right[def_var_idx];
    if (ty_idx >= (NodeIdx)nodes->node_len) {
        LOG_ERR("型ノードが不正です: %u", ty_idx);
        return ErrOutOfRange;
    }

    NodeIdx inner_ty;
    if (is_mut_ty(nodes, ty_idx, &inner_ty)) {
        // `ret`で代入されるブロックの名前は、戻り値の型の変数
        if (nodes->kind[inner_ty] == RetTy) {
            inner_ty = block_var_ty(self, ret_ty_idx);
            if (inner_ty == UINT32_MAX) {
                return ErrMemAllocFailed;
            }
        }
        const int r = gen_mut_def(self, nodes->left[def_var_idx],
            inner_ty, nodes->right[stmt_idx]);
        if (r < 0) {
            return r;
        }
        *break_loop = 1;
        return 0;
    }
    if (is_inline_ty(nodes, ty_idx, &inner_ty)) {
        const int r = define_inline_var(self, nodes->left[def_var_idx],
            inner_ty, nodes->right[stmt_idx]);
        if (r < 0) {
            return r;
        }
        *break_loop = 1;
        return 0;
    }

    if (nodes->kind[ty_idx] == PubTy) {
        LOG_ERR("`pub`は関数の戻り値の型にだけ使えます");
        return -1;
    }

    const uint32_t ptr_ty = ptr_ty_of(self, ty_idx);
    if (ptr_ty != 0) {
        const int r = gen_ptr_def(self, nodes->left[def_var_idx],
            ptr_ty, nodes->right[stmt_idx]);
        if (r < 0) {
            return r;
        }
        *break_loop = 1;
        return 0;
    }

    // 構造体の変数の定義と、構造体を返すとき
    const int handled = gen_struct_def(self, def_var_idx, nodes->right[stmt_idx]);
    if (handled < 0) {
        return handled;
    }
    if (handled == 1) {
        *break_loop = 1;
        return 0;
    }

    // `ident: ret = value` は value を関数の戻り値の型で返す
    const int is_ret = nodes->kind[ty_idx] == RetTy;
    // `[型]` は式を中の型で計算し、最後の値だけを指定領域に置く
    NodeIdx value_ty_idx = is_ret ? ret_ty_idx : ty_idx;
    int is_stack = 0;
    int is_static = 0;

    switch (nodes->kind[value_ty_idx]) {
        case MemStack:
            value_ty_idx = nodes->left[value_ty_idx];
            is_stack = 1;
            break;
        case MemStatic:
            value_ty_idx = nodes->left[value_ty_idx];
            is_static = 1;
            break;
        default:
            break;
    }

    value_ty_idx = subst_ty(self, value_ty_idx);
    // `ret`でポインタを返す場合
    const uint32_t ret_ptr = is_ret ? ptr_ty_of(self, value_ty_idx) : 0;
    if (ret_ptr != 0) {
        gen_ptr_value(self, ret_ptr, nodes->right[stmt_idx], result);
    } else {
        TRY_GEN_EXPR(gen_expr(self, value_ty_idx, nodes->right[stmt_idx], result));
    }

    if ((is_stack && !is_ret) || is_static) {
        enum InstructionType slot_ty;
        if (nodes->kind[value_ty_idx] != TyName ||
            resolve_ty_name(nodes->left[value_ty_idx], &slot_ty) == -1) {
            LOG_ERR("メモリ領域に置けない型です");
            return -1;
        }
        const int r = is_static
            ? inject_static_alloc(self, *result, result, resolve_ty_opsize(slot_ty))
            : inject_stack_alloc(self, *result, result, resolve_ty_opsize(slot_ty));
        if (r < 0) {
            return -1;
        }
    }

    // 定義された変数の情報を登録
    if (push_var_info(self->var_table, nodes->left[def_var_idx], *result) == ErrMemAllocFailed) {
        return ErrMemAllocFailed;
    }

    if (is_ret && inline_ctx != NULL) {
        // 命令は出さず、値を呼び出し元に渡す
        inline_ctx->result = *result;
        inline_ctx->returned = 1;
    } else if (is_ret) {
        // i64の関数は64bitで返す。それ以外は今まで通り32bit
        enum InstructionType ret_ty = IRT_I32;
        enum InstructionType declared;
        if (nodes->kind[value_ty_idx] == TyName &&
            resolve_ty_name(nodes->left[value_ty_idx], &declared) == 0 &&
            declared == IRT_I64) {
            ret_ty = IRT_I64;
        }
        if (ret_ptr != 0) {
            ret_ty = IRT_I64;
        }
        const int r = push_ssa_ir(
            &self->ssa, IRK_Ret, ret_ty, 0, *result, 0);
        if (r < 0) {
            LOG_ERR("IR命令の追加に失敗しました");
            return r;
        }
    }
    *break_loop = 1;
    return 0;
}