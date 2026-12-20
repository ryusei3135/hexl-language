#include "allocator.h"
#include "common.h"


static int find_reg_slot(
    const struct RegisterAllocator* self,
    const NodeIdx reg_num
) {
    for (uint32_t i = 0; i < self->reg_room_len; i++) {
        if (self->reg_numbers[i] == reg_num) {
            return (int)i;
        }
    }
    return -1;
}

int reserv_reg(struct RegisterAllocator* self, const NodeIdx reg_num) {
    if (self == NULL) {
        return -1;
    }
    const int slot = find_reg_slot(self, reg_num);
    if (slot < 0) {
        return -1;
    }
    if (self->reg_room[slot] == RS_Reserved) {
        return RS_Reserved;
    }
    self->reg_room[slot] = RS_Reserved;
    return RS_Available;
}

int free_reg(struct RegisterAllocator* self, const NodeIdx reg_num) {
    if (self == NULL) {
        return -1;
    }
    const int slot = find_reg_slot(self, reg_num);
    if (slot < 0 || self->reg_room[slot] == RS_Available) {
        LOG_ERR("レジスタが予約されていません: %u", reg_num);
        return -1;
    }
    const NodeIdx value_idx = self->reg_values[slot];
    if (value_idx != UINT32_MAX && value_idx < self->values_len &&
        self->values[value_idx].kind == VLK_Register &&
        self->values[value_idx].reg_num == reg_num) {
        self->values[value_idx].kind = VLK_Released;
        self->values[value_idx].reg_num = UINT32_MAX;
    }
    self->reg_room[slot] = RS_Available;
    self->reg_values[slot] = UINT32_MAX;
    return 0;
}
