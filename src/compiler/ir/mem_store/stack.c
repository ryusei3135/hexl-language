/*
*  stack領域に配置する値のirの処理
*/
#include "asmgen.h"

#include "mem_store.h"

// 型にスタック領域に配置する情報を挿入する関数、失敗の場合負の数
// # 引数
// .2 base_ty_idx
// stackのバイトサイズ
int inject_stack_alloc(struct IR* self, const NodeIdx base_ty_idx, NodeIdx* out, const enum OpSize s) {
    if (self == NULL || out == NULL) {
        return -1;
    }
    if (self->val_idx_count == UINT32_MAX) {
        return -1;
    }

    // スタックに置いても値IDは元の値のまま(新しいIDは定義されない)
    *out = base_ty_idx;

    // stackフレームのどこに配置するかのidx
    const NodeIdx stack_frame_info_idx = get_stack_frame_idx(&self->ssa, s);
    
    if (push_ssa_ir(
            &self->ssa, IRK_Mem, IRT_STACK,
            base_ty_idx, stack_frame_info_idx, 0) == -1) {
        return -1;
    }

    return 0;
}