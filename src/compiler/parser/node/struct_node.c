#include "node_mem.h"


// 構造体のジェネリックの初期化
static int init_generic_node(struct StructDefNodes* self) {
    self->generic_idx = (NodeIdx**)malloc(sizeof(NodeIdx*) * INIT_MALLOC_MEM_LEN);
    if (self->generic_idx == NULL) {
        return ErrMemAllocFailed;
    }

    self->generic_cap = INIT_MALLOC_MEM_LEN;
    self->generic_len = 0;
    return 0;
}

// 構造体のフィールドの初期化
static int init_struct_field_node(struct StructDefNodes* self) {
    self->fields = (struct StructField**)malloc(sizeof(struct StructField*) * INIT_MALLOC_MEM_LEN);

    if (self->fields == NULL) {
        return ErrMemAllocFailed;
    }

    self->field_cap = INIT_MALLOC_MEM_LEN;
    self->field_len = 0;
}

// 構造体のノードの初期化
int init_struct_def_node(struct StructDefNodes* self) {
    if (init_struct_field_node(self) == ErrMemAllocFailed) {
        return ErrMemAllocFailed;
    }

    if (init_generic_node(self) == ErrMemAllocFailed) {
        free(self->fields);
        return ErrMemAllocFailed;
    }

    self->name_idx = MALLOC_NODE_IDX;
    self->size = MALLOC_NODE_IDX;
    if (self->name_idx == NULL || self->size == NULL) {
        free(self->fields);
        free(self->generic_idx);

        free(self->name_idx);
        free(self->size);
        return ErrMemAllocFailed;
    }

    self->cap = INIT_MALLOC_MEM_LEN;
    self->len = 0;

    return 0;
}

void del_struct_def_node(struct StructDefNodes* self) {
    free(self->fields);
    free(self->generic_idx);
    free(self->name_idx);
    free(self->size);
}



int find_struct(const struct StructDefNodes* self, const NodeIdx name_idx) {
    for (int i = 0; i < self->len; i++) {
        if (strcmp(str_table_get(self->name_idx[i]), str_table_get(name_idx)) == 0) {
            return i;
        }
    }
    return -1;
}

// add_struct_fieldで使う関数、フィールドのメモリを拡張する
static int realloc_field_mem(struct StructDefNodes* self, const NodeIdx struct_idx) {
    // フィールドのメモリが足りなくなった
    if (self->field_cap[struct_idx] <= self->field_len[struct_idx]) {
        int new_cap = self->field_cap[struct_idx] + INIT_MALLOC_MEM_LEN;

        REALLOC_NODE_IDX(f_tmp, self->fields[struct_idx]);
        if (f_tmp == NULL) {
            return ErrMemAllocFailed;
        }
        
        self->fields[struct_idx] = f_tmp;
        self->field_cap[struct_idx] = new_cap;
    }

    return 0;
}

// 構造体のフィールドのパディングを作成
void make_struct_padding(struct Parser* self, const NodeIdx struct_idx) {
    // 末尾のパディング
    uint32_t align = 1;
    for (int i = 0; i < self->struct_nodes.field_len; i++) {
        if (self->struct_nodes.fields[struct_idx][i].size > align) align = self->struct_nodes.fields[struct_idx][i].size;
    }
    self->struct_nodes.size = (self->struct_nodes.size[struct_idx] + align - 1) / align * align;
}

// 指定されたidxにある構造体にフィールドを追加する
// 重複した名前のフィールドがある場合はpanic
int add_struct_field(struct Parser* self, const NodeIdx struct_idx, const NodeIdx name, const NodeIdx ty) {
    struct StructDefNodes* struct_node = &self->struct_nodes;
    uint32_t size = 0;
    if (self->nodes.kind[ty] == TyName) {
        const char* t = str_table_get(self->nodes.left[ty]);
        if (strcmp(t, "char") == 0) size = 1;
        if (strcmp(t, "int") == 0) size = 4;
        if (strcmp(t, "i64") == 0) size = 8;
    }
    if (size == 0) {
        LOG_ERR("フィールドの型はchar, int, i64だけです: %s", str_table_get(name));
        exit(1);
    }
    // フィールドのメモリが足りなくなった
    if (realloc_field_mem(struct_node, struct_idx) == ErrMemAllocFailed) {
        return ErrMemAllocFailed;
    }

    for (int i = 0; i < struct_node->field_len[struct_idx]; i++) {
        if (strcmp(str_table_get(struct_node->fields[name][i].name_idx), str_table_get(name)) == 0) {
            LOG_ERR("フィールドが重複しています: %s", str_table_get(name));
            exit(1);
        }
    }

    if (struct_node->field_len[struct_idx] >= MAX_FIELDS) {
        LOG_ERR("フィールドが多すぎます");
        exit(1);
    }
    const uint32_t offset = (struct_node->size[struct_idx] + size - 1) / size * size;
    struct_node->fields[struct_idx][struct_node->field_len[struct_idx]++] = (struct StructField){name, ty, offset, size};
    struct_node->size[struct_idx] = offset + size;
    return 0;
}

// この関数では構造体の名前だけ登録
// 戻り値に構造体のidx
int make_new_struct(struct StructDefNodes* self, const NodeIdx name_idx) {
    if (find_struct(self, name_idx) == -1) {
        LOG_ERR("すでに定義されている %s", str_table_get(name_idx));
        return -1;
    }

    if (self->cap <= self->len) {
        int new_cap = self->cap + INIT_MALLOC_MEM_LEN;

        REALLOC_NODE_IDX(tmp_ni, self->name_idx);
    }

    self->name_idx[self->len] = name_idx;
    self->len++;
    return self->len - 1;
}