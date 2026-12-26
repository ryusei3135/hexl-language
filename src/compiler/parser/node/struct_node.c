#include "node_mem.h"


// 構造体のジェネリックの初期化
static int init_generic_node(struct StructDefNodes* self) {
    self->generic_idx = (uint32_t**)calloc(INIT_MALLOC_MEM_LEN, sizeof(uint32_t*));
    self->generic_cap = (uint32_t*)calloc(INIT_MALLOC_MEM_LEN, sizeof(uint32_t));
    self->generic_len = (uint32_t*)calloc(INIT_MALLOC_MEM_LEN, sizeof(uint32_t));
    if (self->generic_idx == NULL || self->generic_cap == NULL || self->generic_len == NULL) {
        return ErrMemAllocFailed;
    }

    return 0;
}

// 構造体のフィールドの初期化
static int init_struct_field_node(struct StructDefNodes* self) {
    self->fields = (struct StructField**)calloc(INIT_MALLOC_MEM_LEN, sizeof(struct StructField*));
    self->field_cap = (uint32_t*)calloc(INIT_MALLOC_MEM_LEN, sizeof(uint32_t));
    self->field_len = (uint32_t*)calloc(INIT_MALLOC_MEM_LEN, sizeof(uint32_t));
    if (self->fields == NULL || self->field_cap == NULL || self->field_len == NULL) {
        return ErrMemAllocFailed;
    }

    return 0;
}

// 構造体のノードの初期化
int init_struct_def_node(struct StructDefNodes* self) {
    self->name_idx = NULL;
    self->fields = NULL;
    self->field_cap = NULL;
    self->field_len = NULL;
    self->generic_idx = NULL;
    self->generic_len = NULL;
    self->generic_cap = NULL;
    self->size = NULL;
    self->len = 0;
    self->cap = 0;

    if (init_struct_field_node(self) == ErrMemAllocFailed) {
        goto allocation_failed;
    }

    if (init_generic_node(self) == ErrMemAllocFailed) {
        goto allocation_failed;
    }

    self->name_idx = MALLOC_NODE_IDX;
    self->size = (uint32_t*)malloc(sizeof(uint32_t) * INIT_MALLOC_MEM_LEN);
    if (self->name_idx == NULL || self->size == NULL) {
        goto allocation_failed;
    }

    self->cap = INIT_MALLOC_MEM_LEN;
    return 0;

allocation_failed:
    free(self->fields);
    free(self->field_cap);
    free(self->field_len);
    free(self->generic_idx);
    free(self->generic_cap);
    free(self->generic_len);
    free(self->name_idx);
    free(self->size);
    self->fields = NULL;
    self->field_cap = NULL;
    self->field_len = NULL;
    self->generic_idx = NULL;
    self->generic_cap = NULL;
    self->generic_len = NULL;
    self->name_idx = NULL;
    self->size = NULL;
    return ErrMemAllocFailed;
}

void del_struct_def_node(struct StructDefNodes* self) {
    for (int i = 0; i < self->len; i++) {
        free(self->fields[i]);
        free(self->generic_idx[i]);
    }
    free(self->fields);
    free(self->field_cap);
    free(self->field_len);
    free(self->generic_idx);
    free(self->generic_cap);
    free(self->generic_len);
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

        struct StructField* f_tmp = (struct StructField*)realloc(self->fields[struct_idx], sizeof(struct StructField) * new_cap);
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
    for (uint32_t i = 0; i < self->struct_nodes.field_len[struct_idx]; i++) {
        if (self->struct_nodes.fields[struct_idx][i].size > align) align = self->struct_nodes.fields[struct_idx][i].size;
    }
    self->struct_nodes.size[struct_idx] = (self->struct_nodes.size[struct_idx] + align - 1) / align * align;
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

    for (uint32_t i = 0; i < struct_node->field_len[struct_idx]; i++) {
        if (strcmp(str_table_get(struct_node->fields[struct_idx][i].name_idx), str_table_get(name)) == 0) {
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
    if (find_struct(self, name_idx) != -1) {
        LOG_ERR("すでに定義されている %s", str_table_get(name_idx));
        return -1;
    }

    if (self->cap <= self->len) {
        int new_cap = self->cap + INIT_MALLOC_MEM_LEN;

        NodeIdx* new_name_idx = (NodeIdx*)realloc(
            self->name_idx, sizeof(NodeIdx) * (size_t)new_cap);
        if (new_name_idx == NULL) {
            return ErrMemAllocFailed;
        }
        self->name_idx = new_name_idx;

        struct StructField** new_fields = (struct StructField**)realloc(
            self->fields, sizeof(struct StructField*) * (size_t)new_cap);
        if (new_fields == NULL) {
            return ErrMemAllocFailed;
        }
        self->fields = new_fields;

        uint32_t* new_field_cap = (uint32_t*)realloc(
            self->field_cap, sizeof(uint32_t) * (size_t)new_cap);
        if (new_field_cap == NULL) {
            return ErrMemAllocFailed;
        }
        self->field_cap = new_field_cap;

        uint32_t* new_field_len = (uint32_t*)realloc(
            self->field_len, sizeof(uint32_t) * (size_t)new_cap);
        if (new_field_len == NULL) {
            return ErrMemAllocFailed;
        }
        self->field_len = new_field_len;

        uint32_t** new_generic_idx = (uint32_t**)realloc(
            self->generic_idx, sizeof(uint32_t*) * (size_t)new_cap);
        if (new_generic_idx == NULL) {
            return ErrMemAllocFailed;
        }
        self->generic_idx = new_generic_idx;

        uint32_t* new_generic_cap = (uint32_t*)realloc(
            self->generic_cap, sizeof(uint32_t) * (size_t)new_cap);
        if (new_generic_cap == NULL) {
            return ErrMemAllocFailed;
        }
        self->generic_cap = new_generic_cap;

        uint32_t* new_generic_len = (uint32_t*)realloc(
            self->generic_len, sizeof(uint32_t) * (size_t)new_cap);
        if (new_generic_len == NULL) {
            return ErrMemAllocFailed;
        }
        self->generic_len = new_generic_len;

        uint32_t* new_size = (uint32_t*)realloc(
            self->size, sizeof(uint32_t) * (size_t)new_cap);
        if (new_size == NULL) {
            return ErrMemAllocFailed;
        }
        self->size = new_size;

        self->cap = new_cap;
    }

    const int struct_idx = self->len;
    self->name_idx[struct_idx] = name_idx;
    self->fields[struct_idx] = NULL;
    self->field_cap[struct_idx] = 0;
    self->field_len[struct_idx] = 0;
    self->generic_idx[struct_idx] = NULL;
    self->generic_cap[struct_idx] = 0;
    self->generic_len[struct_idx] = 0;
    self->size[struct_idx] = 0;
    self->len++;
    return struct_idx;
}