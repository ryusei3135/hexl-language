/*
*  変数の情報にアクセスするファイル
*/

#include "def_var.h"

// 変数が定義されているノードのidx
int get_var_def_idx(const struct VarTable* self, const NodeIdx name_idx) {
    for (uint32_t idx = 0; self->len > idx; idx++) {
        if (self->var_name_idx[idx] == name_idx) {
            return self->var_def_idx[idx];
        }
    }

    return -1;
}