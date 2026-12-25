/*
*  変数の情報にアクセスするファイル
*/

#include "def_var.h"

int find_var(const struct VarTable* self, const NodeIdx name_idx) {
    // 同じ名前でも出現ごとに文字列テーブルのidxが違うので、文字列で比較する
    const char* name = str_table_get(name_idx);
    // 後から定義したものを優先する
    for (uint32_t idx = self->len; idx-- > 0;) {
        if (strcmp(str_table_get(self->var_name_idx[idx]), name) == 0) {
            return (int)idx;
        }
    }
    return -1;
}

// 変数が定義されているノードのidx
int get_var_def_idx(const struct VarTable* self, const NodeIdx name_idx) {
    const int idx = find_var(self, name_idx);
    return idx < 0 ? -1 : (int)self->var_def_idx[idx];
}
