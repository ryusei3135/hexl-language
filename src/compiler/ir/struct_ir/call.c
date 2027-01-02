#include "internal.h"


// `expected`は戻り値を受け取る構造体(なければ -1)。`Data::new()`の型引数の推論に使う
struct Callee find_callee(struct IR* self, const NodeIdx call_idx, const int expected) {
    const struct Nodes* n = self->nodes;
    const NodeIdx member = n->left[call_idx];
    // `func<int>()`
    if (n->kind[member] == GenericTy) {
        struct Callee c = {0};
        const int instance = instantiate_func(self, member);
        c.name_idx = self->instances[instance].symbol_idx;
        read_signature(self, &c, (uint32_t)self->instances[instance].func_idx, instance);
        return c;
    }
    // `func()`
    if (n->kind[member] == Var) {
        const char* func = str_table_get(n->left[member]);
        for (uint32_t i = 0; i < self->func_nodes->node_len; i++) {
            if (self->func_nodes->generics[i] != UINT32_MAX ||
                strcmp(str_table_get(self->func_nodes->func_name_idx[i]), func) != 0) {
                continue;
            }
            struct Callee c = {0};
            c.name_idx = self->func_nodes->func_name_idx[i];
            read_signature(self, &c, i, -1);
            return c;
        }
        FAIL("関数がありません: %s", func);
    }
    const NodeIdx obj = n->left[member];
    // 具体化で文字列テーブルが動くので、コピーしておく
    char method[256];
    snprintf(method, sizeof(method), "%s", str_table_get(n->right[member]));

    struct Callee c = {0};
    // `Struct::func()` はselfなし、`var.method()` はselfあり
    const int is_path = n->kind[member] == PathGet;
    int def = -1;
    if (n->kind[member] == ChainGet) {
        // 型だけを調べる。手前の呼び出しの命令は`gen_call_ir`で出す
        const struct Callee prev = find_callee(self, obj, -1);
        def = prev.ret_struct;
        if (def < 0) {
            FAIL("構造体を返さないので`.%s()`をつなげられません: %s", method, str_table_get(prev.name_idx));
        }
        c.self_def = def;
    } else if (is_path) {
        def = find_struct(self->struct_def_node, obj);
        if (def < 0) {
            FAIL("structではありません: %s", str_table_get(obj));
        }
    } else {
        const int slot = find_var(self->var_table, obj);
        if (slot >= 0) {
            def = self->var_table->var_struct[slot];
        }
        if (def < 0) {
            if (find_struct(self->struct_def_node, obj) >= 0) {
                FAIL("selfを取らない関数は`%s::%s()`で呼んでください", str_table_get(obj), method);
            }
            FAIL("構造体の変数ではありません: %s", str_table_get(obj));
        }
        c.self_base = self->var_table->var_def_idx[slot];
        c.self_def = def;
    }

    // `Data::new()`は、受け取る型か今の型から型引数を決める
    if (is_path && struct_generic_len(self, def) > 0) {
        const int k = expected >= 0 ? find_instance(self, expected) : -1;
        const int inferred = k >= 0 && self->instances[k].template_idx == def
            ? expected : current_instance_of(self, def);
        if (inferred < 0) {
            FAIL("型引数を推論できません: %s::%s()", struct_name(self, def), method);
        }
        def = inferred;
    }

    const int instance = find_instance(self, def);
    const int template_idx = instance >= 0 ? self->instances[instance].template_idx : def;
    char name[512];
    snprintf(name, sizeof(name), "%s.%s", struct_name(self, template_idx), method);
    for (uint32_t i = 0; i < self->func_nodes->node_len; i++) {
        if (strcmp(str_table_get(self->func_nodes->func_name_idx[i]), name) != 0) {
            continue;
        }
        c.name_idx = self->func_nodes->func_name_idx[i];
        if (instance >= 0) {
            char symbol[512];
            const int len = snprintf(symbol, sizeof(symbol), "%s.%s", struct_name(self, def), method);
            const int symbol_idx = push_str_table(symbol, (uint32_t)len);
            if (symbol_idx < 0) {
                FAIL("メモリの確保に失敗しました");
            }
            c.name_idx = (NodeIdx)symbol_idx;
        }

        read_signature(self, &c, i, instance);

        if (c.has_self && is_path) {
            FAIL("%s はselfを取るので、変数から`:`で呼んでください", name);
        }
        if (!c.has_self && !is_path) {
            FAIL("%s は`%s::%s()`で呼んでください", name, struct_name(self, template_idx), method);
        }
        // `Self*`は`ret self`を書いても、呼び出した側のオブジェクトを返す
        c.returns_self = c.has_self && c.ret_struct == c.self_def &&
            (is_self_ref_ty(n, self->func_nodes->ret_ty_idx[i]) ||
             !has_ret(self, self->func_nodes->body_start[i]));
        return c;
    }
    FAIL("メソッドがありません: %s", name);
}


// inline関数の本体を呼び出し位置に展開する。`values`は計算済みの引数
static NodeIdx gen_inline_call(struct IR*restrict self, const struct Callee*restrict c,
    const NodeIdx*restrict values, const uint32_t dest) {
    const struct Nodes* n = self->nodes;
    const char* name = str_table_get(c->name_idx);
    for (const struct InlineCtx* p = inline_ctx; p != NULL; p = p->parent) {
        if (p->func_idx == c->func_idx) {
            FAIL("inline関数は再帰できません: %s", name);
        }
    }

    // 本体からは引数だけが見える
    struct VarTable vars;
    if (init_var_table(&vars) == ErrMemAllocFailed) {
        FAIL("メモリの確保に失敗しました");
    }
    const int first = c->has_self ? 1 : 0;
    for (int i = 0; i < c->params_len; i++) {
        const NodeIdx param_name = n->left[c->params[i]];
        const int r = i < first
            ? push_struct_var(&vars, param_name, c->self_def, c->self_base)
            : push_var_info(&vars, param_name, values[i - first]);
        if (r == ErrMemAllocFailed) {
            FAIL("メモリの確保に失敗しました");
        }
        if (i >= first) {
            const int caller = self->instance;
            self->instance = c->instance;
            vars.var_ptr[vars.len - 1] = ptr_ty_of(self, c->param_tys[i]);
            self->instance = caller;
        }
    }

    struct InlineCtx ctx = {c->func_idx, c->ret_struct, dest, UINT32_MAX, 0, inline_ctx};
    struct VarTable* caller_vars = self->var_table;
    const int caller_instance = self->instance;
    const int caller_ret_struct = self->ret_struct;
    const uint32_t caller_label_scope = label_scope;
    const uint32_t caller_self_ref = self->self_ref_base;
    self->self_ref_base = is_self_ref_ty(n, self->func_nodes->ret_ty_idx[c->func_idx])
        ? c->self_base : UINT32_MAX;
    label_scope = label_scope_count++;
    self->var_table = &vars;
    self->instance = c->instance;
    self->ret_struct = c->ret_struct;
    inline_ctx = &ctx;

    if (gen_scope_expr(self, self->func_nodes->body_start[c->func_idx], c->ret_ty_idx) < 0) {
        exit(1);
    }

    inline_ctx = ctx.parent;
    // `ret`がなく`self`を返すメソッド
    if (!ctx.returned && c->has_self && c->ret_struct >= 0 && c->ret_struct == c->self_def) {
        copy_struct(self, c->ret_struct, c->self_base, dest);
        ctx.returned = 1;
    }
    self->var_table = caller_vars;
    label_scope = caller_label_scope;
    self->instance = caller_instance;
    self->ret_struct = caller_ret_struct;
    self->self_ref_base = caller_self_ref;
    del_var_table(&vars);

    if (!ctx.returned && (c->ret_struct >= 0 || n->kind[c->ret_ty_idx] != NullTy)) {
        FAIL("inline関数に`ret`がありません: %s", name);
    }
    return ctx.result;
}

static uint32_t gen_receiver(struct IR* self, const NodeIdx call_idx);

// `c->self_base`が決まっている呼び出しの命令を出す
static NodeIdx gen_call_resolved(struct IR*restrict self, const NodeIdx call_idx, const struct Callee*restrict c, const uint32_t dest) {
    const struct Nodes* n = self->nodes;
    const NodeIdx list = n->right[call_idx];
    const int first = c->has_self ? 1 : 0;
    const int argc = (int)n->right[list];
    // 後ろの引数は省略できる。省略した引数は0になる
    const int want = c->params_len - first;
    if (argc > want) {
        FAIL("引数の数が違います: %s", str_table_get(c->name_idx));
    }
    const int total = c->params_len + (c->ret_struct >= 0);
    if (!c->is_inline && total > MAX_ARGS) {
        FAIL("引数は%d個までです", MAX_ARGS);
    }

    // 入れ子の呼び出しがあるので、引数の値を先にすべて計算する
    NodeIdx values[MAX_ARGS];
    for (int i = 0; i < argc; i++) {
        const NodeIdx ty_idx = c->param_tys[first + i];
        const NodeIdx expr = self->scopes->idxs[n->left[list] + i];
        const uint32_t ptr_ty = ptr_ty_of(self, ty_idx);
        if (ptr_ty != 0) {
            gen_ptr_value(self, ptr_ty, expr, &values[i]);
        } else if (gen_expr(self, ty_idx, expr, &values[i]) < 0) {
            exit(1);
        }
    }
    for (int i = argc; i < want; i++) {
        const NodeIdx ty_idx = c->param_tys[first + i];
        if (ptr_ty_of(self, ty_idx) != 0 || resolve_struct_ty(self, ty_idx) >= 0) {
            FAIL("ポインタと構造体の引数は省略できません: %s", str_table_get(c->name_idx));
        }
        values[i] = number(self, reg_ty(self, ty_idx), "0");
    }

    if (c->is_inline) {
        return gen_inline_call(self, c, values, dest);
    }

    if (c->ret_struct >= 0) {
        emit(self, IRK_ArgAddr, IRT_I64, UINT32_MAX, dest, 0);
    }
    if (c->has_self) {
        emit(self, IRK_ArgAddr, IRT_I64, UINT32_MAX, c->self_base, 0);
    }
    for (int i = 0; i < want; i++) {
        emit(self, IRK_Arg, reg_ty(self, c->param_tys[first + i]), UINT32_MAX, values[i], 0);
    }

    NodeIdx result = UINT32_MAX;
    enum InstructionType ty = IRT_FUNC;
    if (c->ret_struct < 0 && n->kind[c->ret_ty_idx] != NullTy) {
        ty = reg_ty(self, c->ret_ty_idx);
        result = self->val_idx_count++;
    }
    emit(self, IRK_Call, ty, result, c->name_idx, (NodeIdx)total);
    return result;
}

// `dest`は構造体を返すときの書き込み先。戻り値がスカラーならその値を返す
NodeIdx gen_call_ir(struct IR*restrict self, const NodeIdx call_idx, const struct Callee*restrict c, const uint32_t dest) {
    const NodeIdx member = self->nodes->left[call_idx];
    if (self->nodes->kind[member] != ChainGet) {
        return gen_call_resolved(self, call_idx, c, dest);
    }
    // チェーンは引数より先に手前の呼び出しを実行して、その戻り値を`self`にする
    struct Callee chained = *c;
    chained.self_base = gen_receiver(self, self->nodes->left[member]);
    return gen_call_resolved(self, call_idx, &chained, dest);
}

// チェーンの手前の呼び出しを実行して、次の`self`になるオブジェクトを返す
static uint32_t gen_receiver(struct IR* self, const NodeIdx call_idx) {
    const NodeIdx member = self->nodes->left[call_idx];
    struct Callee c = find_callee(self, call_idx, -1);
    if (!c.returns_self) {
        const uint32_t dest = alloc_object(self, self->struct_def_node->size[c.ret_struct]);
        gen_call_ir(self, call_idx, &c, dest);
        return dest;
    }
    // `self`を返すメソッドは、コピーではなく呼び出した側のオブジェクトを続けて使う
    if (self->nodes->kind[member] == ChainGet) {
        c.self_base = gen_receiver(self, self->nodes->left[member]);
        // 手前は実行済みなので、変数から呼んだのと同じ形にする
        const uint32_t unused = alloc_object(self, self->struct_def_node->size[c.ret_struct]);
        gen_call_resolved(self, call_idx, &c, unused);
        return c.self_base;
    }
    const uint32_t unused = alloc_object(self, self->struct_def_node->size[c.ret_struct]);
    gen_call_ir(self, call_idx, &c, unused);
    return c.self_base;
}

int gen_value_call(struct IR*restrict self, const NodeIdx ty_idx, const NodeIdx node_idx, NodeIdx*restrict out_value) {
    const struct Callee c = find_callee(self, node_idx, -1);
    if (c.ret_struct >= 0 || self->nodes->kind[c.ret_ty_idx] == NullTy ||
        ptr_ty_of(self, c.ret_ty_idx) != 0 ||
        scalar_ty(self, c.ret_ty_idx) != scalar_ty(self, ty_idx)) {
        FAIL("戻り値の型が式の型と違います: %s", str_table_get(c.name_idx));
    }
    *out_value = gen_call_ir(self, node_idx, &c, 0);
    return 0;
}

int gen_stmt_call(struct IR* self, const NodeIdx node_idx) {
    const struct Callee c = find_callee(self, node_idx, -1);
    const uint32_t dest = c.ret_struct >= 0 ? alloc_object(self, self->struct_def_node->size[c.ret_struct]) : 0;
    gen_call_ir(self, node_idx, &c, dest);
    return 0;
}