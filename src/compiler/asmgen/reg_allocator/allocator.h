#pragma once

#include "ssa.h"


enum RegisterStatus {
    RS_Available = 0,
    RS_Reserved = 1,
};

enum ValueLocationKind {
    VLK_Unassigned,
    VLK_Register,
    VLK_Stack,
    VLK_Released,
};

struct ValueLocation {
    enum ValueLocationKind kind;
    NodeIdx reg_num;
    enum InstructionType type;
};

struct RegisterAllocator {
    int* reg_room;
    NodeIdx* reg_numbers;
    NodeIdx* reg_values;
    struct ValueLocation* values;
    uint32_t reg_room_len;
    uint32_t values_len;
    uint32_t next_reg;
};

int init_register_allocator(
    struct RegisterAllocator* self,
    const NodeIdx* reg_numbers,
    uint32_t reg_room_len,
    uint32_t values_len
);
void del_register_allocator(struct RegisterAllocator* self);
void reset_register_allocator(struct RegisterAllocator* self);
int allocate_value_register(
    struct RegisterAllocator* self,
    NodeIdx value_idx,
    enum InstructionType type,
    NodeIdx* out_reg_num,
    NodeIdx* out_spilled_value,
    NodeIdx* out_spilled_reg,
    enum InstructionType* out_spilled_type
);
int get_value_location(
    const struct RegisterAllocator* self,
    NodeIdx value_idx,
    struct ValueLocation* out_location
);
int release_value(struct RegisterAllocator* self, NodeIdx value_idx);
int reserv_reg(struct RegisterAllocator* self, NodeIdx reg_num);
int free_reg(struct RegisterAllocator* self, NodeIdx reg_num);
