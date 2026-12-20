#pragma once

#include "common.h"

struct MemAllocator {
    NodeIdx* value_slots;
    uint8_t* slot_used;
    uint32_t values_len;
    uint32_t slots_len;
};

// 初期化し、管理するSSA値数とstack slot数を設定する。
int init_mem_allocator(
    struct MemAllocator* self,
    uint32_t values_len,
    uint32_t slots_len
);
// アロケータの領域を解放する。
void del_mem_allocator(struct MemAllocator* self);
// 値とslotの対応をすべて初期状態に戻す。
void reset_mem_allocator(struct MemAllocator* self);
// 値に空きslotを割り当て、offset取得用に対応を記録する。
int allocate_stack_slot(struct MemAllocator* self, NodeIdx value_idx);
// 値に割り当て済みのstack slotのrbp相対offsetを取得する。
int get_stack_slot_offset(
    const struct MemAllocator* self,
    NodeIdx value_idx,
    uint64_t* out_offset
);
// 値のslotを解放し、後続の割り当てで再利用可能にする。
int release_stack_slot(struct MemAllocator* self, NodeIdx value_idx);
