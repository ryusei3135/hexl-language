#include "mem_allocator.h"


int init_mem_allocator(
    struct MemAllocator* self,
    const uint32_t values_len,
    const uint32_t slots_len
) {
    if (self == NULL) {
        return -1;
    }

    memset(self, 0, sizeof(*self));
    if (values_len > 0) {
        self->value_slots = (NodeIdx*)calloc(
            values_len, sizeof(*self->value_slots));
        if (self->value_slots == NULL) {
            del_mem_allocator(self);
            return -1;
        }
    }
    if (slots_len > 0) {
        self->slot_used = (uint8_t*)calloc(
            slots_len, sizeof(*self->slot_used));
        if (self->slot_used == NULL) {
            del_mem_allocator(self);
            return -1;
        }
    }

    self->values_len = values_len;
    self->slots_len = slots_len;
    reset_mem_allocator(self);
    return 0;
}

void del_mem_allocator(struct MemAllocator* self) {
    if (self == NULL) {
        return;
    }
    free(self->value_slots);
    free(self->slot_used);
    memset(self, 0, sizeof(*self));
}

void reset_mem_allocator(struct MemAllocator* self) {
    if (self == NULL) {
        return;
    }
    for (uint32_t i = 0; i < self->values_len; i++) {
        self->value_slots[i] = UINT32_MAX;
    }
    if (self->slots_len > 0) {
        memset(self->slot_used, 0, sizeof(*self->slot_used) * self->slots_len);
    }
}

int allocate_stack_slot(struct MemAllocator* self, const NodeIdx value_idx) {
    if (self == NULL || value_idx >= self->values_len ||
        self->value_slots == NULL ||
        (self->slots_len > 0 && self->slot_used == NULL) ||
        self->value_slots[value_idx] != UINT32_MAX) {
        return -1;
    }

    for (uint32_t slot = 0; slot < self->slots_len; slot++) {
        if (self->slot_used[slot] == 0) {
            const uint64_t offset = ((uint64_t)slot + 1) * 8;
            if (offset > INT32_MAX) {
                LOG_ERR("スタックスロットのoffsetが大きすぎます");
                return -1;
            }
            self->slot_used[slot] = 1;
            self->value_slots[value_idx] = slot;
            return 0;
        }
    }

    LOG_ERR("スタックスロットを確保できません: %u", value_idx);
    return -1;
}

int get_stack_slot_offset(
    const struct MemAllocator* self,
    const NodeIdx value_idx,
    uint64_t* out_offset
) {
    if (self == NULL || out_offset == NULL || value_idx >= self->values_len ||
        self->value_slots == NULL ||
        (self->slots_len > 0 && self->slot_used == NULL)) {
        return -1;
    }
    const NodeIdx slot = self->value_slots[value_idx];
    if (slot >= self->slots_len || self->slot_used[slot] == 0) {
        return -1;
    }

    *out_offset = ((uint64_t)slot + 1) * 8;
    return 0;
}

int release_stack_slot(struct MemAllocator* self, const NodeIdx value_idx) {
    if (self == NULL || value_idx >= self->values_len ||
        self->value_slots == NULL ||
        (self->slots_len > 0 && self->slot_used == NULL)) {
        return -1;
    }
    const NodeIdx slot = self->value_slots[value_idx];
    if (slot >= self->slots_len || self->slot_used[slot] == 0) {
        return -1;
    }

    self->slot_used[slot] = 0;
    self->value_slots[value_idx] = UINT32_MAX;
    return 0;
}
