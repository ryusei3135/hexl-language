/*
*  構造体、メソッドの呼び出し、引数のIRを作る
*/

#include "ssa.h"
#include "ir.h"
#include "asmgen.h"

#include "def_tables/def_tables.h"
#include "mem_store/mem_store.h"
#include "struct_ir.h"

// System V ABI のレジスタ渡しの数
#define MAX_ARGS 6

#define FAIL(...) do { LOG_ERR(__VA_ARGS__); exit(1); } while (0)

static void emit(struct IR* self, const enum InstructionKind k, const enum InstructionType t,
    const NodeIdx val, const NodeIdx l, const NodeIdx r) {
    if (push_ssa_ir(&self->ssa, k, t, val, l, r) < 0) {
        FAIL("IR命令の追加に失敗しました");
    }
}

// スタックにオブジェクトの場所を確保してbaseを返す
static uint32_t alloc_object(struct IR* self, const uint32_t size) {
    self->count_stack_size = ((self->count_stack_size + 7u) & ~7u) + ((size + 7u) & ~7u);
    return self->count_stack_size;
}

// `[型]`の外側を外し、ジェネリックは型引数に置き換える
static NodeIdx value_ty(const struct IR* self, NodeIdx ty_idx) {
    if (self->nodes->kind[ty_idx] == MemStack) {
        ty_idx = self->nodes->left[ty_idx];
    }
    return subst_ty(self, ty_idx);
}

static enum InstructionType scalar_ty(const struct IR* self, NodeIdx ty_idx) {
    ty_idx = value_ty(self, ty_idx);
    enum InstructionType ty;
    if (self->nodes->kind[ty_idx] != TyName ||
        resolve_ty_name(self->nodes->left[ty_idx], &ty) == -1) {
        FAIL("ここで使える型は整数の型だけです");
    }
    return ty;
}

static const char* struct_name(const struct IR* self, const int def) {
    return str_table_get(self->struct_def_node->name_idx[def]);
}

// フィールドの番号を返す
static int find_field(const struct IR* self, const int def, const NodeIdx name_idx) {
    const struct StructDefNodes* sn = self->struct_def_node;
    for (NodeIdx i = 0; i < sn->field_len[def]; i++) {
        if (strcmp(str_table_get(sn->fields[def][i].name_idx), str_table_get(name_idx)) == 0) {
            return i;
        }
    }
    FAIL("%s にフィールドがありません: %s", struct_name(self, def), str_table_get(name_idx));
}

static NodeIdx load(struct IR* self, const enum InstructionType ty, const uint32_t base, const uint32_t offset) {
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
static enum InstructionType reg_ty(const struct IR* self, const NodeIdx ty_idx) {
    return ptr_ty_of(self, ty_idx) != 0 ? IRT_I64 : scalar_ty(self, ty_idx);
}

static uint32_t gen_ptr_expr(struct IR*restrict self, const NodeIdx expr, NodeIdx*restrict out_value);
static struct Callee find_callee(struct IR* self, const NodeIdx call_idx, const int expected);
static NodeIdx gen_call_ir(struct IR*restrict self, const NodeIdx call_idx, const struct Callee*restrict c, const uint32_t dest);

void gen_ptr_value(struct IR*restrict self, const uint32_t want, const NodeIdx expr, NodeIdx*restrict out_value) {
    if (gen_ptr_expr(self, expr, out_value) != want) {
        FAIL("ポインタの型が違います");
    }
}

// 値の型が`ty`(ポインタでなければ InstructionType)になる式を生成する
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

// `name: int* = value`
int gen_ptr_def(struct IR* self, const NodeIdx name_idx, const uint32_t ptr_ty, const NodeIdx value_idx) {
    NodeIdx value;
    gen_ptr_value(self, ptr_ty, value_idx, &value);
    if (push_var_info(self->var_table, name_idx, value) == ErrMemAllocFailed) {
        return ErrMemAllocFailed;
    }
    self->var_table->var_ptr[self->var_table->len - 1] = ptr_ty;
    return 0;
}

// 式の中の`[ptr]`
int gen_deref(struct IR*restrict self, const NodeIdx ty_idx, const NodeIdx node_idx, NodeIdx*restrict out_value) {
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

// `[ptr] = value`
int gen_deref_assign(struct IR* self, const NodeIdx ptr_idx, const NodeIdx value_idx) {
    NodeIdx ptr;
    const uint32_t ptr_ty = gen_ptr_expr(self, ptr_idx, &ptr);
    const uint32_t depth = PTR_DEPTH(ptr_ty) - 1;
    const NodeIdx value = gen_scalar_or_ptr(self, PTR_BASE(ptr_ty), depth, value_idx);
    emit(self, IRK_StorePtr, depth > 0 ? IRT_I64 : PTR_BASE(ptr_ty), ptr, 0, value);
    return 0;
}

// `name: mut: 型 = value` 再代入できるように、値はスタックに置く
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

// mut変数は参照するたびに読み直す
int gen_mut_load(struct IR*restrict self, const NodeIdx ty_idx, const int slot, NodeIdx*restrict out_value) {
    const enum InstructionType declared = (enum InstructionType)VAR_MUT(self->var_table->var_struct[slot]);
    const enum InstructionType ty = scalar_ty(self, ty_idx);
    if (resolve_ty_byte(resolve_ty_opsize(ty)) > resolve_ty_byte(resolve_ty_opsize(declared))) {
        FAIL("型のサイズが合いません: %s", str_table_get(self->var_table->var_name_idx[slot]));
    }
    *out_value = load(self, ty, self->var_table->var_def_idx[slot], 0);
    return 0;
}

// `name = value`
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

int gen_field_get(struct IR*restrict self, const NodeIdx ty_idx, const NodeIdx node_idx, NodeIdx*restrict out_value) {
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

// 引数の木を左から順に並べる
static void collect(const struct Nodes*restrict n, const NodeIdx idx, NodeIdx*restrict out, int*restrict len) {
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

struct Callee {
    NodeIdx name_idx;
    NodeIdx ret_ty_idx;
    NodeIdx params[MAX_ARGS];
    // 型引数を当てはめた後の引数の型
    NodeIdx param_tys[MAX_ARGS];
    int params_len;
    int has_self;
    // selfとして渡すオブジェクト
    uint32_t self_base;
    // 戻り値が構造体ならその番号、違えば -1
    int ret_struct;
    // inline展開に使う
    int is_inline;
    uint32_t func_idx;
    int instance;
    int self_def;
    // `ret`がなく`self`を返すメソッドなら1。チェーンは同じオブジェクトに続ける
    int returns_self;
};

struct InlineCtx* inline_ctx = NULL;

// 引数と戻り値の型を、呼び出される側の型引数(`instance`)で読む
static void read_signature(struct IR*restrict self, struct Callee*restrict c, const uint32_t func_idx, const int instance) {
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

// 本体に`ret`があれば1。型の呼び出しの`{}`の中も調べる
static int has_ret(const struct IR* self, const NodeIdx scope) {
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

// `self`の中身を`dest`にコピーする
static void copy_struct(struct IR* self, const int def, const uint32_t src, const uint32_t dest) {
    const struct StructField* fields = self->struct_def_node->fields[def];
    for (uint32_t f = 0; f < self->struct_def_node->field_len[def]; f++) {
        const enum InstructionType ty = scalar_ty(self, fields[f].ty_idx);
        emit(self, IRK_Store, ty, dest, fields[f].offset, load(self, ty, src, fields[f].offset));
    }
}

// 戻り値が自分の構造体のメソッドが`ret`せずに終わるときは`self`を返す
// `gen_params`の直後は、変数の0番目が`self`
void gen_self_return(struct IR* self, const uint32_t self_base) {
    copy_struct(self, self->ret_struct, self_base, self->sret_slot | IR_INDIRECT);
}

// `expected`は戻り値を受け取る構造体(なければ -1)。`Data::new()`の型引数の推論に使う
static struct Callee find_callee(struct IR* self, const NodeIdx call_idx, const int expected) {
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

static NodeIdx number(struct IR* self, const enum InstructionType ty, const char* text);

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
static NodeIdx gen_call_ir(struct IR*restrict self, const NodeIdx call_idx, const struct Callee*restrict c, const uint32_t dest) {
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

// 構造体の値を`dest`に書き込む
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

// `name: Struct::func()` 戻り値の型が変数の型になる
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

// ポインタになる式を生成して、その型を返す
static uint32_t gen_ptr_expr(struct IR*restrict self, const NodeIdx expr, NodeIdx*restrict out_value) {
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


// ---- 演算子 ----

// `natural_ty`の戻り値。値の型(InstructionType)のほかに次の2つ
// 数値や比較の結果など、相手の型に合わせられる
#define TY_ANY (-1)
// intとi64などが混ざっている
#define TY_MIXED (-2)
// 32bitを超える数値。64bitの型(i64, u64, isize, usize)に合わせられる
#define TY_BIG (-3)

static int natural_ty(struct IR* self, const NodeIdx expr);

int is_char_ty(const struct Nodes* n, const NodeIdx ty_idx) {
    return n->kind[ty_idx] == TyName && strcmp(str_table_get(n->left[ty_idx]), "char") == 0;
}

static NodeIdx ty_node_of(struct IR* self, const enum InstructionType ty) {
    const char* ty_name = scalar_ty_name(ty);
    const int name = push_str_table(ty_name, (uint32_t)strlen(ty_name));
    const int ty_idx = name < 0 ? -1 : push_nodes(self->nodes, TyName, (NodeIdx)name, UINT32_MAX);
    if (ty_idx < 0) {
        FAIL("メモリの確保に失敗しました");
    }
    return (NodeIdx)ty_idx;
}

// 値`val`を定義した命令の型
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

// 式がポインタならその型、違えば 0。命令は出さない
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

static int unify_ty(const int a, const int b) {
    if (a == TY_ANY) return b;
    if (b == TY_ANY) return a;
    if (a == TY_BIG && (b == IRT_I64 || b == IRT_U64)) return b;
    if (b == TY_BIG && (a == IRT_I64 || a == IRT_U64)) return a;
    return a == b ? a : TY_MIXED;
}

static int natural_ty(struct IR* self, const NodeIdx expr) {
    const struct Nodes* n = self->nodes;
    switch (n->kind[expr]) {
        case NumLiteral: {
            const long long v = strtoll(str_table_get(n->left[expr]), NULL, 10);
            return v < INT32_MIN || v > INT32_MAX ? TY_BIG : TY_ANY;
        }
        case Var: {
            const int slot = find_var(self->var_table, n->left[expr]);
            // エラーは生成するときに出る
            if (slot < 0 || self->var_table->var_ptr[slot] != 0) {
                return TY_ANY;
            }
            const int kind = self->var_table->var_struct[slot];
            if (IS_VAR_MUT(kind)) {
                return VAR_MUT(kind);
            }
            if (kind == -2) {   // inline変数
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

// 型`ty`で式を生成する
static NodeIdx gen_as(struct IR* self, const enum InstructionType ty, const NodeIdx expr) {
    NodeIdx value;
    if (gen_expr(self, ty_node_of(self, ty), expr, &value) < 0) {
        exit(1);
    }
    return value;
}

// 型を外から決められない式(条件など)の型
static enum InstructionType operand_ty(const int ty) {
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

static NodeIdx number(struct IR* self, const enum InstructionType ty, const char* text) {
    const int str = push_str_table(text, (uint32_t)strlen(text));
    if (str < 0) {
        FAIL("メモリの確保に失敗しました");
    }
    const NodeIdx val = self->val_idx_count++;
    emit(self, IRK_Mov, ty, val, (NodeIdx)str, UINT32_MAX);
    return val;
}

static NodeIdx binary(struct IR* self, const enum InstructionKind k, const enum InstructionType ty,
    const NodeIdx left, const NodeIdx right) {
    const NodeIdx val = self->val_idx_count++;
    emit(self, k, ty, val, left, right);
    return val;
}

// charの比較は8bitで行うので、数値もcharに収まる必要がある
static void check_char_literal(const struct IR* self, const NodeIdx expr) {
    const struct Nodes* n = self->nodes;
    if (n->kind[expr] == NumLiteral) {
        const long long v = strtoll(str_table_get(n->left[expr]), NULL, 10);
        if (v < INT8_MIN || v > INT8_MAX) {
            FAIL("charの範囲を超える数値とは比べられません: %lld", v);
        }
    }
}

#define MAX_ASM_OPERANDS 8

int gen_asm_begin(struct IR* self, const NodeIdx begin, const NodeIdx end) {
    const struct Nodes* n = self->nodes;
    NodeIdx names[MAX_ASM_OPERANDS];
    uint32_t bases[MAX_ASM_OPERANDS];
    int slots[MAX_ASM_OPERANDS];
    enum InstructionType types[MAX_ASM_OPERANDS];
    int len = 0;

    // 値の計算はレジスタを使うので、asmブロックに入る前にすべて済ませる
    for (NodeIdx i = begin + 1; i < end; i++) {
        const NodeIdx stmt = self->scopes->idxs[i];
        if (n->kind[stmt] == AsmEnd) {
            break;
        }
        if (n->kind[stmt] != AsmOperand) {
            continue;
        }
        diag_set(n->span[stmt]);
        const NodeIdx name = n->left[stmt];
        const NodeIdx var = n->right[stmt];
        const char* var_name = str_table_get(n->left[var]);
        const int is_imm = n->kind[var] == NumLiteral;
        const int slot = is_imm ? -1 : find_var(self->var_table, n->left[var]);
        if (!is_imm && slot < 0) {
            FAIL("未定義の変数です: %s", var_name);
        }
        if (len >= MAX_ASM_OPERANDS) {
            FAIL("`asm`のオペランドは%d個までです", MAX_ASM_OPERANDS);
        }
        for (int k = 0; k < len; k++) {
            if (strcmp(str_table_get(names[k]), str_table_get(name)) == 0) {
                FAIL("オペランドの名前が重複しています: %s", str_table_get(name));
            }
            if (!is_imm && slots[k] == slot) {
                FAIL("同じ変数を2つのオペランドに指定できません: %s", var_name);
            }
        }
        const int kind = is_imm ? -1 : self->var_table->var_struct[slot];
        const uint32_t ptr_ty = is_imm ? 0 : self->var_table->var_ptr[slot];
        if (is_imm) {
            // 数値はレジスタを使わず、即値としてそのまま埋め込む
            types[len] = IRT_I64;
            bases[len] = n->left[var];
        } else if (kind >= 0) {
            FAIL("構造体は`asm`のオペランドにできません: %s", var_name);
        } else if (IS_VAR_MUT(kind)) {
            // mut変数はその場所を読み書きする
            types[len] = (enum InstructionType)VAR_MUT(kind);
            bases[len] = self->var_table->var_def_idx[slot];
        } else {
            // それ以外は値のコピーを渡すので、書き換えても変数は変わらない
            NodeIdx value;
            if (ptr_ty != 0) {
                gen_ptr_value(self, ptr_ty, var, &value);
                types[len] = IRT_I64;
            } else {
                types[len] = operand_ty(natural_ty(self, var));
                value = gen_as(self, types[len], var);
            }
            bases[len] = alloc_object(self, 8);
            emit(self, IRK_Store, types[len], bases[len], 0, value);
        }
        names[len] = name;
        slots[len] = slot;
        len++;
    }

    emit(self, IRK_AsmBegin, IRT_I32, UINT32_MAX, 0, 0);
    for (int k = 0; k < len; k++) {
        emit(self, IRK_AsmOperand, types[k], slots[k] < 0 ? ASM_IMM : UINT32_MAX, bases[k], names[k]);
    }
    return 0;
}

int gen_compare(struct IR*restrict self, const NodeIdx ty_idx, const NodeIdx node_idx, NodeIdx*restrict out_value) {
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

// `!x` は `x == 0`
int gen_not(struct IR*restrict self, const NodeIdx ty_idx, const NodeIdx node_idx, NodeIdx*restrict out_value) {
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

// `&&` `||`。右辺を飛び越えられるように、結果はスタックに置く
int gen_logical(struct IR*restrict self, const NodeIdx ty_idx, const NodeIdx node_idx, NodeIdx*restrict out_value) {
    const struct Nodes* n = self->nodes;
    const int is_and = n->kind[node_idx] == LogAnd;
    const NodeIdx left = n->left[node_idx];
    const NodeIdx right = n->right[node_idx];
    const enum InstructionType ty = scalar_ty(self, ty_idx);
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

// ---- `jmp.cc` ----

// 比較式に書ける`jmp.cc`。符号つきと符号なしの2つ
static const struct {
    enum NodeKind node;
    enum JmpCc signed_cc;
    enum JmpCc unsigned_cc;
    const char* text;
} jmp_compares[] = {
    {Eq, CC_E, CC_E, "`==`には`jmp.e`(`jmp.z`)"},
    {Ne, CC_NE, CC_NE, "`!=`には`jmp.ne`(`jmp.nz`)"},
    {Lt, CC_L, CC_B, "`<`には`jmp.l`(符号なしは`jmp.b`)"},
    {Gt, CC_G, CC_A, "`>`には`jmp.g`(符号なしは`jmp.a`)"},
    {Le, CC_LE, CC_BE, "`<=`には`jmp.le`(符号なしは`jmp.be`)"},
    {Ge, CC_GE, CC_AE, "`>=`には`jmp.ge`(符号なしは`jmp.ae`)"},
};

static void emit_flags(struct IR* self, const enum InstructionKind k, const enum InstructionType ty,
    const NodeIdx left, const NodeIdx right) {
    emit(self, k, ty, self->val_idx_count++, left, right);
}

// 2つの式を同じ型で生成して、フラグを立てる
static void flags_of(struct IR* self, const enum InstructionKind k,
    const NodeIdx left, const NodeIdx right) {
    const enum InstructionType ty = operand_ty(
        unify_ty(natural_ty(self, left), natural_ty(self, right)));
    if (ty == IRT_I8) {
        if (k != IRK_CmpFlags) {
            FAIL("charの計算はできません(intかi64を使ってください)");
        }
        check_char_literal(self, left);
        check_char_literal(self, right);
    }
    const NodeIdx l = gen_as(self, ty, left);
    const NodeIdx r = gen_as(self, ty, right);
    emit_flags(self, k, ty, l, r);
}

int gen_cond_jmp(struct IR* self, const NodeIdx cond_idx, const uint32_t id, const uint32_t scope) {
    const struct Nodes* n = self->nodes;
    const NodeIdx expr = n->left[cond_idx];
    const enum JmpCc cc = (enum JmpCc)(n->right[cond_idx] & JMP_CC_MASK);
    const int as_value = (n->right[cond_idx] & JMP_AS_VALUE) != 0;
    const enum NodeKind kind = as_value ? Var : n->kind[expr];
    const NodeIdx left = n->left[expr];
    const NodeIdx right = n->right[expr];

    size_t compare = 0;
    const size_t compares_len = sizeof(jmp_compares) / sizeof(jmp_compares[0]);
    while (compare < compares_len && jmp_compares[compare].node != kind) {
        compare++;
    }

    if (compare < compares_len) {
        if (cc != jmp_compares[compare].signed_cc && cc != jmp_compares[compare].unsigned_cc) {
            FAIL("比較の記号と`jmp`の条件が合いません。%sを使います", jmp_compares[compare].text);
        }
        flags_of(self, IRK_CmpFlags, left, right);
    } else if (kind == Sub) {
        // `cmp a, b` は `a - b` と同じフラグを立てる
        flags_of(self, IRK_CmpFlags, left, right);
    } else if (kind == Add) {
        flags_of(self, IRK_AddFlags, left, right);
    } else if (kind == Mul && (cc == CC_O || cc == CC_NO)) {
        // `imul`のoverflowは符号つきの判定なので、符号なしの型では使えない
        const int ty = unify_ty(natural_ty(self, left), natural_ty(self, right));
        if (ty >= 0 && is_unsigned_ty((enum InstructionType)ty)) {
            FAIL("符号なしの型の掛け算には`jmp.o`と`jmp.no`を使えません");
        }
        flags_of(self, IRK_MulFlags, left, right);
    } else {
        // 値を0と比べる。このときoとcarryは立たないので、結果が決まってしまう
        if (cc == CC_O || cc == CC_NO) {
            FAIL("`jmp.o`と`jmp.no`の式は`a + b` `a - b` `a * b`のどれかです");
        }
        if (cc == CC_B || cc == CC_AE) {
            FAIL("`jmp.b`と`jmp.ae`の式は比較か`a - b` `a + b`です");
        }
        NodeIdx value;
        gen_natural(self, expr, &value);
        const enum InstructionType ty = operand_ty(natural_ty(self, expr));
        emit_flags(self, IRK_CmpFlags, ty, value, number(self, ty, "0"));
    }
    emit(self, IRK_Jcc, IRT_I32, (NodeIdx)cc, id, scope);
    return 0;
}
