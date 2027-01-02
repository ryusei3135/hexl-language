#include "asmgen.h"

#include "mem_store.h"

// 値を静的領域に配置する情報を挿入する関数、失敗の場合負の数
// # 引数
// base_ty_idx: 静的領域に保存する値
// s: 値のバイトサイズ
int inject_static_alloc(
    struct IR* self,
    const NodeIdx base_ty_idx,
    NodeIdx* out,
    const enum OpSize s
) {
    if (self == NULL || out == NULL) {
        return -1;
    }
    if (self->val_idx_count == UINT32_MAX) {
        return -1;
    }

    const int size = resolve_ty_byte(s);
    if (size < 0 || self->static_sizes > (uint32_t)INT32_MAX - (uint32_t)size) {
        return -1;
    }

    const NodeIdx value_idx = self->val_idx_count;
    const NodeIdx offset = self->static_sizes;
    if (push_ssa_ir(
            &self->ssa, IRK_Mem, IRT_STATIC,
            value_idx, offset, base_ty_idx) < 0) {
        return -1;
    }

    *out = value_idx;
    self->val_idx_count++;
    self->static_sizes += (uint32_t)size;

    return 0;
}