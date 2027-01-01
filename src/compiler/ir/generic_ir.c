/*
*  ジェネリックの構造体を、型引数ごとの構造体にする(具体化)
*  具体化した構造体は `Data_G_int` という名前で、普通の構造体と同じように扱う
*/

#include "ir.h"

#include "../parser/node/node_mem.h"

#define FAIL(...) do { LOG_ERR(__VA_ARGS__); exit(1); } while (0)


// 型がジェネリックなら、具体化中の型引数に置き換える
NodeIdx subst_ty(const struct IR* self, const NodeIdx ty_idx) {
    if (self->nodes->kind[ty_idx] != Generic) {
        return ty_idx;
    }
    if (self->instance < 0) {
        FAIL("ジェネリックの型はここでは使えません: %s", str_table_get(self->nodes->left[ty_idx]));
    }
    return self->instances[self->instance].args[self->nodes->right[ty_idx]];
}

// 具体化した構造体なら instances の中の位置、違えば -1
int find_instance(const struct IR* self, const int struct_idx) {
    for (int i = 0; i < self->instance_len; i++) {
        if (self->instances[i].struct_idx == struct_idx) {
            return i;
        }
    }
    return -1;
}

// 具体化中の構造体が`template_idx`から作ったものならそのidx、違えば -1
int current_instance_of(const struct IR* self, const int template_idx) {
    if (self->instance < 0 || self->instances[self->instance].template_idx != template_idx) {
        return -1;
    }
    return self->instances[self->instance].struct_idx;
}

uint32_t struct_generic_len(const struct IR* self, const int struct_idx) {
    const NodeIdx list = self->struct_def_node->generics[struct_idx];
    return list == UINT32_MAX ? 0 : self->nodes->right[list];
}

// 型引数に使える型のバイトサイズ
static uint32_t arg_size(const struct IR* self, const NodeIdx ty_idx) {
    if (self->nodes->kind[ty_idx] == TyName) {
        const char* t = str_table_get(self->nodes->left[ty_idx]);
        if (strcmp(t, "char") == 0) return 1;
        if (strcmp(t, "int") == 0) return 4;
        if (strcmp(t, "i64") == 0) return 8;
    }
    FAIL("型引数はchar, int, i64だけです");
}

static struct Instance* new_instance(struct IR* self) {
    if (self->instance_len >= self->instance_cap) {
        const int new_cap = self->instance_cap + INIT_MALLOC_MEM_LEN;
        struct Instance* tmp = realloc(self->instances, sizeof(*tmp) * (size_t)new_cap);
        if (tmp == NULL) {
            FAIL("メモリの確保に失敗しました");
        }
        self->instances = tmp;
        self->instance_cap = new_cap;
    }
    struct Instance* instance = &self->instances[self->instance_len++];
    *instance = (struct Instance){.struct_idx = -1, .template_idx = -1, .func_idx = -1};
    return instance;
}

// 型引数のScopeNodeを読み、今の型引数を当てはめて`args`に入れる
static uint32_t read_type_args(const struct IR*restrict self, const NodeIdx list, const uint32_t expected,
    const char*restrict name, NodeIdx*restrict args) {
    const struct Nodes* nodes = self->nodes;
    const uint32_t len = nodes->right[list];
    if (len != expected || len > MAX_GENERICS) {
        FAIL("型引数の数が違います: %s", name);
    }
    for (uint32_t i = 0; i < len; i++) {
        args[i] = subst_ty(self, self->scopes->idxs[nodes->left[list] + i]);
        arg_size(self, args[i]);
    }
    return len;
}

int instantiate_func(struct IR* self, const NodeIdx callee_idx) {
    const struct Nodes* nodes = self->nodes;
    const struct FuncNodes* funcs = self->func_nodes;
    const char* name = str_table_get(nodes->left[callee_idx]);

    int func_idx = -1;
    for (uint32_t i = 0; i < funcs->node_len; i++) {
        if (funcs->generics[i] != UINT32_MAX &&
            strcmp(str_table_get(funcs->func_name_idx[i]), name) == 0) {
            func_idx = (int)i;
            break;
        }
    }
    if (func_idx < 0) {
        FAIL("ジェネリックの関数がありません: %s", name);
    }

    NodeIdx args[MAX_GENERICS];
    const uint32_t len = read_type_args(self, nodes->right[callee_idx],
        nodes->right[funcs->generics[func_idx]], name, args);

    char symbol[256];
    int n = snprintf(symbol, sizeof(symbol), "%s", name);
    for (uint32_t i = 0; i < len && n >= 0 && n < (int)sizeof(symbol); i++) {
        n += snprintf(symbol + n, sizeof(symbol) - (size_t)n, "_G_%s", str_table_get(nodes->left[args[i]]));
    }
    if (n < 0 || n >= (int)sizeof(symbol)) {
        FAIL("名前が長すぎます");
    }
    for (int i = 0; i < self->instance_len; i++) {
        if (self->instances[i].func_idx >= 0 &&
            strcmp(str_table_get(self->instances[i].symbol_idx), symbol) == 0) {
            return i;
        }
    }

    const int symbol_idx = push_str_table(symbol, (uint32_t)n);
    if (symbol_idx < 0) {
        FAIL("メモリの確保に失敗しました");
    }
    struct Instance* instance = new_instance(self);
    instance->func_idx = func_idx;
    instance->symbol_idx = (NodeIdx)symbol_idx;
    memcpy(instance->args, args, sizeof(*args) * len);
    return self->instance_len - 1;
}

// `template_idx`を`args`で具体化する。作成済みならそれを返す
static int instantiate(struct IR*restrict self, const int template_idx, const NodeIdx*restrict args, const uint32_t len) {
    struct StructDefNodes* sn = self->struct_def_node;

    char name[256];
    int n = snprintf(name, sizeof(name), "%s", str_table_get(sn->name_idx[template_idx]));
    for (uint32_t i = 0; i < len && n >= 0 && n < (int)sizeof(name); i++) {
        n += snprintf(name + n, sizeof(name) - (size_t)n, "_G_%s", str_table_get(self->nodes->left[args[i]]));
    }
    if (n < 0 || n >= (int)sizeof(name)) {
        FAIL("名前が長すぎます");
    }
    const int name_idx = push_str_table(name, (uint32_t)n);
    if (name_idx < 0) {
        FAIL("メモリの確保に失敗しました");
    }
    const int found = find_struct(sn, (NodeIdx)name_idx);
    if (found >= 0) {
        return found;
    }

    const int struct_idx = make_new_struct(sn, (NodeIdx)name_idx);
    if (struct_idx < 0) {
        FAIL("構造体の具体化に失敗しました: %s", name);
    }
    for (uint32_t i = 0; i < sn->field_len[template_idx]; i++) {
        const struct StructField field = sn->fields[template_idx][i];
        NodeIdx ty_idx = field.ty_idx;
        uint32_t size = field.size;
        if (self->nodes->kind[ty_idx] == Generic) {
            ty_idx = args[self->nodes->right[ty_idx]];
            size = arg_size(self, ty_idx);
        }
        if (push_struct_field(sn, struct_idx, field.name_idx, ty_idx, size) == ErrMemAllocFailed) {
            FAIL("メモリの確保に失敗しました");
        }
    }
    pad_struct(sn, struct_idx);

    struct Instance* instance = new_instance(self);
    instance->struct_idx = struct_idx;
    instance->template_idx = template_idx;
    memcpy(instance->args, args, sizeof(*args) * len);
    return struct_idx;
}

// 型が構造体ならその番号、違えば -1。`Data<int>`はここで具体化する
int resolve_struct_ty(struct IR* self, NodeIdx ty_idx) {
    const struct Nodes* nodes = self->nodes;
    struct StructDefNodes* sn = self->struct_def_node;
    if (nodes->kind[ty_idx] == MemStack) {
        ty_idx = nodes->left[ty_idx];
    }
    ty_idx = subst_ty(self, ty_idx);

    if (nodes->kind[ty_idx] == TyName) {
        const int def = find_struct(sn, nodes->left[ty_idx]);
        if (def < 0 || struct_generic_len(self, def) == 0) {
            return def;
        }
        // 構造体の中では、型引数を省いた自分の名前は今の型を指す
        const int current = current_instance_of(self, def);
        if (current < 0) {
            FAIL("型引数が必要です: %s", str_table_get(sn->name_idx[def]));
        }
        return current;
    }
    if (nodes->kind[ty_idx] != GenericTy) {
        return -1;
    }

    const int def = find_struct(sn, nodes->left[ty_idx]);
    if (def < 0 || struct_generic_len(self, def) == 0) {
        FAIL("ジェネリックの構造体ではありません: %s", str_table_get(nodes->left[ty_idx]));
    }
    NodeIdx args[MAX_GENERICS];
    const uint32_t len = read_type_args(self, nodes->right[ty_idx], struct_generic_len(self, def),
        str_table_get(nodes->left[ty_idx]), args);
    return instantiate(self, def, args, len);
}
