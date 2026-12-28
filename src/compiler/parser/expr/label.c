#include "expr.h"


// parse.c
int push_label_idx(struct Parser* self, const NodeIdx label_str_idx);

// 今の関数のラベルのidを返す。なければ -1
int get_label_id(const struct Parser* self, const NodeIdx name_idx) {
    const char* name = str_table_get(name_idx);
    for (int i = 0; i < (int)self->label_len; i++) {
        if (strcmp(str_table_get(self->label_str_idx[i]), name) == 0) {
            // 表には今の関数のラベルだけが順に並んでいるので、位置からidが決まる
            return (int)self->label_id - (int)self->label_len + i;
        }
    }
    return -1;
}

// ラベルのノードを生成するjmpに使える
NodeIdx make_label_node(struct Parser* self, const NodeIdx def_name_idx) {
    advance_tkn(self);
    if (get_label_id(self, def_name_idx) >= 0) {
        LOG_ERR("ラベルが重複しています: %s", str_table_get(def_name_idx));
        exit(1);
    }
    if (push_label_idx(self, def_name_idx) == ErrMemAllocFailed) {
        LOG_ERR("ラベルの追加に失敗しました");
        exit(1);
    }
    const NodeIdx ty_idx = push_nodes(&self->nodes, LabelTy, UINT32_MAX, UINT32_MAX);
    return push_nodes(&self->nodes, Label, ty_idx, self->label_id++);
}