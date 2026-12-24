/*
*  変数の情報にアクセスするファイル
*/

#include "def_var.h"

// 変数が定義されているノードのidx
int get_var_def_idx(const struct VarTable* self, const NodeIdx name_idx) {
    // 同じ名前でも出現ごとに文字列テーブルのidxが違うので、文字列で比較する
    const char* name = str_table_get(name_idx);
    // 後から定義したものを優先する
    for (uint32_t idx = self->len; idx-- > 0;) {
        if (strcmp(str_table_get(self->var_name_idx[idx]), name) == 0) {
            return self->var_def_idx[idx];
        }
    }

    return -1;
}