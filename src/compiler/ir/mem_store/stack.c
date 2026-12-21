/*
*  stack領域に配置する値のirの処理
*/


#include "mem_store.h"

// 型にスタック領域に配置する情報を挿入する関数、失敗の場合負の数
// # 引数
// .2 base_ty_idx
// stackのバイトサイズ
// .3 alloc_len
// この引数は確保するスタックの長さ、バイトサイズではない
int inject_stack_alloc(struct IR* self, const NodeIdx base_ty_idx, const int alloc_len, NodeIdx* out) {
    if (self == NULL || out == NULL || alloc_len < 0) {
        return -1;
    }
    if (self->val_idx_count == UINT32_MAX) {
        return -1;
    }
    *out = self->val_idx_count;
    if (push_ssa_ir(
            &self->ssa, IRK_Mem, IRT_STACK,
            *out, base_ty_idx, alloc_len) == -1) {
        return -1;
    }

    return 0;
}