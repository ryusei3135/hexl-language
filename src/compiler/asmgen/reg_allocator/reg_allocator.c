#include "allocator.h"
#include "common.h"

static int allocation_size_fits(uint32_t count, size_t element_size) {
    if (count == 0) {
        return 1;
    }
    const size_t bytes = (size_t)count * element_size;
    return bytes / element_size == (size_t)count;
}

int init_register_allocator(
    struct RegisterAllocator* self,
    const NodeIdx* reg_numbers,
    const uint32_t reg_room_len,
    const uint32_t values_len
) {
    if (self == NULL || (reg_room_len > 0 && reg_numbers == NULL) ||
        !allocation_size_fits(reg_room_len, sizeof(*self->reg_room)) ||
        !allocation_size_fits(reg_room_len, sizeof(*self->reg_numbers)) ||
        !allocation_size_fits(reg_room_len, sizeof(*self->reg_values)) ||
        !allocation_size_fits(values_len, sizeof(*self->values))) {
        return -1;
    }

    memset(self, 0, sizeof(*self));
    if (reg_room_len > 0) {
        self->reg_room = (int*)calloc(reg_room_len, sizeof(*self->reg_room));
        self->reg_numbers = (NodeIdx*)malloc(
            sizeof(*self->reg_numbers) * (size_t)reg_room_len);
        self->reg_values = (NodeIdx*)malloc(
            sizeof(*self->reg_values) * (size_t)reg_room_len);
        if (self->reg_room == NULL || self->reg_numbers == NULL ||
            self->reg_values == NULL) {
            del_register_allocator(self);
            return -1;
        }
        memcpy(self->reg_numbers, reg_numbers,
            sizeof(*self->reg_numbers) * (size_t)reg_room_len);
    }

    if (values_len > 0) {
        self->values = (struct ValueLocation*)calloc(
            values_len, sizeof(*self->values));
        if (self->values == NULL) {
            del_register_allocator(self);
            return -1;
        }
    }

    self->reg_room_len = reg_room_len;
    self->values_len = values_len;
    reset_register_allocator(self);
    return 0;
}

void del_register_allocator(struct RegisterAllocator* self) {
    if (self == NULL) {
        return;
    }
    free(self->reg_room);
    free(self->reg_numbers);
    free(self->reg_values);
    free(self->values);
    memset(self, 0, sizeof(*self));
}

void reset_register_allocator(struct RegisterAllocator* self) {
    if (self == NULL) {
        return;
    }
    for (uint32_t i = 0; i < self->reg_room_len; i++) {
        self->reg_room[i] = RS_Available;
        self->reg_values[i] = UINT32_MAX;
    }
    for (uint32_t i = 0; i < self->values_len; i++) {
        self->values[i].kind = VLK_Unassigned;
        self->values[i].reg_num = UINT32_MAX;
    }
    self->next_reg = 0;
}

int allocate_value_register(
    struct RegisterAllocator* self,
    const NodeIdx value_idx,
    const enum InstructionType type,
    NodeIdx* out_reg_num,
    NodeIdx* out_spilled_value,
    NodeIdx* out_spilled_reg,
    enum InstructionType* out_spilled_type
) {
    if (self == NULL || out_reg_num == NULL || out_spilled_value == NULL ||
        out_spilled_reg == NULL || out_spilled_type == NULL ||
        value_idx >= self->values_len) {
        return -1;
    }
    if (self->values[value_idx].kind != VLK_Unassigned &&
        self->values[value_idx].kind != VLK_Released) {
        LOG_ERR("value idx はすでに割り当てられています: %u", value_idx);
        return -1;
    }

    *out_reg_num = UINT32_MAX;
    *out_spilled_value = UINT32_MAX;
    *out_spilled_reg = UINT32_MAX;
    *out_spilled_type = IRT_I32;

    if (self->reg_room_len == 0) {
        self->values[value_idx].kind = VLK_Stack;
        self->values[value_idx].reg_num = UINT32_MAX;
        self->values[value_idx].type = type;
        return 0;
    }

    uint32_t selected = UINT32_MAX;
    for (uint32_t offset = 0; offset < self->reg_room_len; offset++) {
        uint32_t candidate = (self->next_reg + offset) % self->reg_room_len;
        if (self->reg_room[candidate] == RS_Available) {
            selected = candidate;
            break;
        }
    }

    if (selected == UINT32_MAX) {
        for (uint32_t offset = 0; offset < self->reg_room_len; offset++) {
            uint32_t candidate = (self->next_reg + offset) % self->reg_room_len;
            if (self->reg_values[candidate] != UINT32_MAX) {
                selected = candidate;
                break;
            }
        }
        if (selected == UINT32_MAX) {
            self->values[value_idx].kind = VLK_Stack;
            self->values[value_idx].reg_num = UINT32_MAX;
            self->values[value_idx].type = type;
            return 0;
        }

        const NodeIdx spilled_value = self->reg_values[selected];
        *out_spilled_value = spilled_value;
        *out_spilled_reg = self->reg_numbers[selected];
        *out_spilled_type = self->values[spilled_value].type;
        self->values[spilled_value].kind = VLK_Stack;
        self->values[spilled_value].reg_num = UINT32_MAX;
    }

    const NodeIdx reg_num = self->reg_numbers[selected];
    self->reg_room[selected] = RS_Reserved;
    self->reg_values[selected] = value_idx;
    self->values[value_idx].kind = VLK_Register;
    self->values[value_idx].reg_num = reg_num;
    self->values[value_idx].type = type;
    self->next_reg = (selected + 1) % self->reg_room_len;
    *out_reg_num = reg_num;
    return 0;
}

int get_value_location(
    const struct RegisterAllocator* self,
    const NodeIdx value_idx,
    struct ValueLocation* out_location
) {
    if (self == NULL || out_location == NULL || value_idx >= self->values_len ||
        self->values[value_idx].kind == VLK_Unassigned ||
        self->values[value_idx].kind == VLK_Released) {
        return -1;
    }
    *out_location = self->values[value_idx];
    return 0;
}

int release_value(struct RegisterAllocator* self, const NodeIdx value_idx) {
    if (self == NULL || value_idx >= self->values_len) {
        return -1;
    }
    if (self->values[value_idx].kind == VLK_Register) {
        if (free_reg(self, self->values[value_idx].reg_num) == -1) {
            return -1;
        }
    } else if (self->values[value_idx].kind == VLK_Unassigned ||
               self->values[value_idx].kind == VLK_Released) {
        return -1;
    } else {
        self->values[value_idx].kind = VLK_Released;
    }
    return 0;
}
