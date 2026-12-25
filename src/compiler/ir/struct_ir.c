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

static enum InstructionType scalar_ty(const struct IR* self, NodeIdx ty_idx) {
    if (self->nodes->kind[ty_idx] == MemStack) {
        ty_idx = self->nodes->left[ty_idx];
    }
    enum InstructionType ty;
    if (self->nodes->kind[ty_idx] != TyName ||
        resolve_ty_name(self->nodes->left[ty_idx], &ty) == -1 ||
        (ty != IRT_I8 && ty != IRT_I32 && ty != IRT_I64)) {
        FAIL("ここで使える型はchar, int, i64です");
    }
    return ty;
}

// 型が構造体ならその定義、違えば NULL
static const struct StructDef* struct_of(const struct IR* self, NodeIdx ty_idx) {
    if (self->nodes->kind[ty_idx] == MemStack) {
        ty_idx = self->nodes->left[ty_idx];
    }
    if (self->nodes->kind[ty_idx] != TyName) {
        return NULL;
    }
    return find_struct(str_table_get(self->nodes->left[ty_idx]));
}

static const struct StructField* find_field(const struct StructDef* def, const NodeIdx name_idx) {
    for (int i = 0; i < def->field_len; i++) {
        if (strcmp(str_table_get(def->fields[i].name_idx), str_table_get(name_idx)) == 0) {
            return &def->fields[i];
        }
    }
    FAIL("%s にフィールドがありません: %s", str_table_get(def->name_idx), str_table_get(name_idx));
}

static NodeIdx load(struct IR* self, const enum InstructionType ty, const uint32_t base, const uint32_t offset) {
    const NodeIdx val = self->val_idx_count++;
    emit(self, IRK_Load, ty, val, base, offset);
    return val;
}

int gen_field_get(struct IR* self, const NodeIdx ty_idx, const NodeIdx node_idx, NodeIdx* out_value) {
    const NodeIdx obj = self->nodes->left[node_idx];
    const int slot = find_var(self->var_table, obj);
    if (slot < 0 || self->var_table->var_struct[slot] == NULL) {
        FAIL("構造体の変数ではありません: %s", str_table_get(obj));
    }
    const struct StructField* field =
        find_field(self->var_table->var_struct[slot], self->nodes->right[node_idx]);
    const enum InstructionType ty = scalar_ty(self, field->ty_idx);
    if (ty != scalar_ty(self, ty_idx)) {
        FAIL("フィールドの型が式の型と違います: %s", str_table_get(field->name_idx));
    }
    *out_value = load(self, ty, self->var_table->var_def_idx[slot], field->offset);
    return 0;
}

// 引数の木を左から順に並べる
static void collect(const struct Nodes* n, const NodeIdx idx, NodeIdx* out, int* len) {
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
    int params_len;
    int has_self;
    // selfとして渡すオブジェクト
    uint32_t self_base;
    const struct StructDef* ret_struct;
};

static struct Callee find_callee(const struct IR* self, const NodeIdx call_idx) {
    const struct Nodes* n = self->nodes;
    const NodeIdx member = n->left[call_idx];
    const NodeIdx obj = n->left[member];
    const char* method = str_table_get(n->right[member]);

    struct Callee c = {0};
    // `Struct::func()` はselfなし、`var:method()` はselfあり
    const int is_path = n->kind[member] == PathGet;
    const struct StructDef* def = NULL;
    if (is_path) {
        def = find_struct(str_table_get(obj));
        if (def == NULL) {
            FAIL("structではありません: %s", str_table_get(obj));
        }
    } else {
        const int slot = find_var(self->var_table, obj);
        if (slot >= 0) {
            def = self->var_table->var_struct[slot];
        }
        if (def == NULL) {
            if (find_struct(str_table_get(obj)) != NULL) {
                FAIL("selfを取らない関数は`%s::%s()`で呼んでください", str_table_get(obj), method);
            }
            FAIL("構造体の変数ではありません: %s", str_table_get(obj));
        }
        c.self_base = self->var_table->var_def_idx[slot];
    }

    char name[256];
    snprintf(name, sizeof(name), "%s.%s", str_table_get(def->name_idx), method);
    for (uint32_t i = 0; i < self->func_nodes->node_len; i++) {
        if (strcmp(str_table_get(self->func_nodes->func_name_idx[i]), name) != 0) {
            continue;
        }
        c.name_idx = self->func_nodes->func_name_idx[i];
        c.ret_ty_idx = self->func_nodes->ret_ty_idx[i];
        while (n->kind[c.ret_ty_idx] == PubTy) {
            c.ret_ty_idx = n->left[c.ret_ty_idx];
        }
        collect(n, self->func_nodes->param_idx[i], c.params, &c.params_len);
        c.has_self = c.params_len > 0 && n->kind[n->right[c.params[0]]] == NullTy;
        c.ret_struct = struct_of(self, c.ret_ty_idx);
        if (c.has_self && is_path) {
            FAIL("%s はselfを取るので、変数から`:`で呼んでください", name);
        }
        if (!c.has_self && !is_path) {
            FAIL("%s は`%s::%s()`で呼んでください", name, str_table_get(def->name_idx), method);
        }
        return c;
    }
    FAIL("メソッドがありません: %s", name);
}

// `dest`は構造体を返すときの書き込み先。戻り値がスカラーならその値を返す
static NodeIdx gen_call_ir(struct IR* self, const NodeIdx call_idx, const struct Callee* c, const uint32_t dest) {
    const struct Nodes* n = self->nodes;
    const NodeIdx list = n->right[call_idx];
    const int first = c->has_self ? 1 : 0;
    const int argc = (int)n->right[list];
    if (argc != c->params_len - first) {
        FAIL("引数の数が違います: %s", str_table_get(c->name_idx));
    }
    const int total = c->params_len + (c->ret_struct != NULL);
    if (total > MAX_ARGS) {
        FAIL("引数は%d個までです", MAX_ARGS);
    }

    // 入れ子の呼び出しがあるので、引数の値を先にすべて計算する
    NodeIdx values[MAX_ARGS];
    for (int i = 0; i < argc; i++) {
        const NodeIdx ty_idx = n->right[c->params[first + i]];
        const NodeIdx expr = self->scopes->idxs[n->left[list] + i];
        if (gen_expr(self, ty_idx, expr, &values[i]) < 0) {
            exit(1);
        }
    }

    if (c->ret_struct != NULL) {
        emit(self, IRK_ArgAddr, IRT_I64, UINT32_MAX, dest, 0);
    }
    if (c->has_self) {
        emit(self, IRK_ArgAddr, IRT_I64, UINT32_MAX, c->self_base, 0);
    }
    for (int i = 0; i < argc; i++) {
        emit(self, IRK_Arg, scalar_ty(self, n->right[c->params[first + i]]), UINT32_MAX, values[i], 0);
    }

    NodeIdx result = UINT32_MAX;
    enum InstructionType ty = IRT_FUNC;
    if (c->ret_struct == NULL && n->kind[c->ret_ty_idx] != NullTy) {
        ty = scalar_ty(self, c->ret_ty_idx);
        result = self->val_idx_count++;
    }
    emit(self, IRK_Call, ty, result, c->name_idx, (NodeIdx)total);
    return result;
}

int gen_value_call(struct IR* self, const NodeIdx ty_idx, const NodeIdx node_idx, NodeIdx* out_value) {
    const struct Callee c = find_callee(self, node_idx);
    if (c.ret_struct != NULL || self->nodes->kind[c.ret_ty_idx] == NullTy ||
        scalar_ty(self, c.ret_ty_idx) != scalar_ty(self, ty_idx)) {
        FAIL("戻り値の型が式の型と違います: %s", str_table_get(c.name_idx));
    }
    *out_value = gen_call_ir(self, node_idx, &c, 0);
    return 0;
}

int gen_stmt_call(struct IR* self, const NodeIdx node_idx) {
    const struct Callee c = find_callee(self, node_idx);
    const uint32_t dest = c.ret_struct != NULL ? alloc_object(self, c.ret_struct->size) : 0;
    gen_call_ir(self, node_idx, &c, dest);
    return 0;
}

// 構造体の値を`dest`に書き込む
static void gen_struct_value(struct IR* self, const struct StructDef* def, const NodeIdx expr, const uint32_t dest) {
    const struct Nodes* n = self->nodes;
    NodeIdx values[MAX_FIELDS];

    switch (n->kind[expr]) {
        case StructLit: {
            const NodeIdx list = n->left[expr];
            int done[MAX_FIELDS] = {0};
            for (NodeIdx i = 0; i < n->right[list]; i++) {
                const NodeIdx init = self->scopes->idxs[n->left[list] + i];
                const struct StructField* field = find_field(def, n->left[init]);
                const int f = (int)(field - def->fields);
                if (done[f]) {
                    FAIL("フィールドが2回指定されています: %s", str_table_get(field->name_idx));
                }
                done[f] = 1;
                if (gen_expr(self, field->ty_idx, n->right[init], &values[f]) < 0) {
                    exit(1);
                }
            }
            for (int f = 0; f < def->field_len; f++) {
                if (!done[f]) {
                    FAIL("フィールドが指定されていません: %s", str_table_get(def->fields[f].name_idx));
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
            for (int f = 0; f < def->field_len; f++) {
                values[f] = load(self, scalar_ty(self, def->fields[f].ty_idx), src, def->fields[f].offset);
            }
            break;
        }
        case CallExpr: {
            const struct Callee c = find_callee(self, expr);
            if (c.ret_struct != def) {
                FAIL("戻り値の構造体の型が違います: %s", str_table_get(c.name_idx));
            }
            gen_call_ir(self, expr, &c, dest);
            return;
        }
        default:
            FAIL("構造体 %s の値が必要です", str_table_get(def->name_idx));
    }

    for (int f = 0; f < def->field_len; f++) {
        emit(self, IRK_Store, scalar_ty(self, def->fields[f].ty_idx), dest, def->fields[f].offset, values[f]);
    }
}

int gen_struct_def(struct IR* self, const NodeIdx def_var_idx, const NodeIdx value_idx) {
    const struct Nodes* n = self->nodes;
    const NodeIdx ty_idx = n->right[def_var_idx];

    if (n->kind[ty_idx] == RetTy) {
        if (self->ret_struct == NULL) {
            if (n->kind[value_idx] == StructLit) {
                FAIL("`ret {}`は構造体を返す関数でだけ使えます");
            }
            return 0;
        }
        gen_struct_value(self, self->ret_struct, value_idx, self->sret_slot | IR_INDIRECT);
        emit(self, IRK_END_FUNC, IRT_FUNC, UINT32_MAX, 0, 0);
        return 1;
    }

    const struct StructDef* def = struct_of(self, ty_idx);
    if (def == NULL) {
        return 0;
    }
    const uint32_t base = alloc_object(self, def->size);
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

    self->ret_struct = struct_of(self, ret_ty_idx);
    const int hidden = self->ret_struct != NULL;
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
            r = push_struct_var(self->var_table, name, find_struct(owner), slots[i + hidden] | IR_INDIRECT);
        } else {
            const NodeIdx val = load(self, scalar_ty(self, ty_idx), slots[i + hidden], 0);
            r = push_var_info(self->var_table, name, val);
        }
        if (r == ErrMemAllocFailed) {
            return ErrMemAllocFailed;
        }
    }
    return 0;
}
