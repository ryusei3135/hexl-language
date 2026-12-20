/*
*  ssaをGASのx64アセンブリコードに変換する
*/

#include <limits.h>
#include <stdarg.h>

#include "asmgen.h"
#include "ssa.h"

#include "mem_allocator/mem_allocator.h"
#include "reg_allocator/allocator.h"
#include "x64/x64.h"


static const NodeIdx ALLOCATABLE_REGISTERS[] = {8, 9};


static int flush_stack_asmcode(struct AsmGen* self) {
    if (self->stack_code_len == 0) {
        return 0;
    }
    if (push_asmcode(self, self->stack_asmcode, self->stack_code_len) == -1) {
        LOG_ERR("アセンブリコードの連結に失敗しました");
        return -1;
    }

    self->stack_code_len = 0;
    return 0;
}

static int append_stack_asmcode(
    struct AsmGen* self,
    const char* code,
    size_t code_len
) {
    if (self == NULL || (code_len > 0 && code == NULL) ||
        self->stack_code_len > STACK_ASMCODE_CAP) {
        return -1;
    }

    while (code_len > 0) {
        if (self->stack_code_len == STACK_ASMCODE_CAP &&
            flush_stack_asmcode(self) == -1) {
            return -1;
        }

        const size_t available = STACK_ASMCODE_CAP - self->stack_code_len;
        const size_t chunk_len = code_len < available ? code_len : available;
        memcpy(self->stack_asmcode + self->stack_code_len, code, chunk_len);
        self->stack_code_len += (uint32_t)chunk_len;
        code += chunk_len;
        code_len -= chunk_len;

        if (self->stack_code_len == STACK_ASMCODE_CAP &&
            flush_stack_asmcode(self) == -1) {
            return -1;
        }
    }
    return 0;
}

static int append_asmcode_format(
    struct AsmGen* self,
    const char* format,
    ...
) {
    char text[128];
    va_list args;
    va_start(args, format);
    int len = vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    if (len < 0 || (size_t)len >= sizeof(text)) {
        LOG_ERR("アセンブリ命令の整形に失敗しました");
        return -1;
    }
    return append_stack_asmcode(self, text, (size_t)len);
}

static int update_max_value(
    const NodeIdx value,
    uint64_t* max_value,
    int* has_values
) {
    if (value == UINT32_MAX) {
        LOG_ERR("IRに無効な値idxがあります");
        return -1;
    }
    if (!*has_values || value > *max_value) {
        *max_value = value;
    }
    *has_values = 1;
    return 0;
}

static int get_frame_size(
    const struct Instructions* instructions,
    uint32_t label_idx,
    uint64_t* out_frame_size
) {
    uint64_t max_value = 0;
    int has_values = 0;

    for (uint32_t i = label_idx + 1;
         i < instructions->ir_len && instructions->kinds[i] != IRK_Label;
         i++) {
        int result = 0;
        switch (instructions->kinds[i]) {
            case IRK_Mov:
                result = update_max_value(
                    instructions->val_idx[i], &max_value, &has_values);
                break;
            case IRK_Add:
            case IRK_Sub:
            case IRK_Mul:
            case IRK_Div:
                result = update_max_value(
                    instructions->val_idx[i], &max_value, &has_values);
                if (result == 0) {
                    result = update_max_value(
                        instructions->left_idx[i], &max_value, &has_values);
                }
                if (result == 0) {
                    result = update_max_value(
                        instructions->right_idx[i], &max_value, &has_values);
                }
                break;
            case IRK_Ret:
                result = update_max_value(
                    instructions->left_idx[i], &max_value, &has_values);
                break;
            default:
                LOG_ERR("未対応のIR命令です: %d", instructions->kinds[i]);
                return -1;
        }
        if (result == -1) {
            return -1;
        }
    }

    if (!has_values) {
        *out_frame_size = 0;
        return 0;
    }

    const uint64_t raw_size = (max_value + 1) * 8;
    if (raw_size > (uint64_t)INT32_MAX - 15) {
        LOG_ERR("関数のスタック領域が大きすぎます");
        return -1;
    }
    *out_frame_size = (raw_size + 15) & ~UINT64_C(15);
    return 0;
}

static const char* get_stack_slot_txt(
    const struct MemAllocator* memory_allocator,
    NodeIdx value,
    char* buffer,
    size_t buffer_size
) {
    uint64_t offset;
    if (buffer == NULL || buffer_size == 0 ||
        get_stack_slot_offset(memory_allocator, value, &offset) == -1) {
        LOG_ERR("IR値のスタックスロットが未登録です: %u", value);
        return NULL;
    }
    const int len = snprintf(
        buffer, buffer_size, "-%llu(%%rbp)", (unsigned long long)offset);
    if (len < 0 || (size_t)len >= buffer_size) {
        LOG_ERR("スタックスロット文字列を生成できません");
        return NULL;
    }
    return buffer;
}

static int append_stack_slot(
    struct AsmGen* self,
    const struct MemAllocator* memory_allocator,
    NodeIdx value
) {
    char buffer[32];
    const char* text = get_stack_slot_txt(
        memory_allocator, value, buffer, sizeof(buffer));
    if (text == NULL) {
        return -1;
    }
    return append_stack_asmcode(self, text, strlen(text));
}

static int append_register(
    struct AsmGen* self,
    NodeIdx reg_num,
    enum InstructionType type
) {
    const enum OpSize size = type == IRT_I32 ? DD : DQ;
    const char* reg = get_x64_register_txt(reg_num, size);
    if (reg == NULL) {
        LOG_ERR("無効なx64レジスタ番号です: %u", reg_num);
        return -1;
    }
    return append_stack_asmcode(self, "%", 1) == -1 ||
        append_stack_asmcode(self, reg, strlen(reg)) == -1 ? -1 : 0;
}

static const char* get_value_operand_txt(
    const struct RegisterAllocator* allocator,
    const struct MemAllocator* memory_allocator,
    NodeIdx value_idx,
    enum InstructionType expected_type,
    char* buffer,
    size_t buffer_size
) {
    struct ValueLocation location;
    if (buffer == NULL || buffer_size == 0 ||
        get_value_location(allocator, value_idx, &location) == -1 ||
        location.type != expected_type) {
        LOG_ERR("IR値の位置または型が無効です: %u", value_idx);
        return NULL;
    }

    int len;
    switch (location.kind) {
        case VLK_Register: {
            const enum OpSize size = location.type == IRT_I32 ? DD : DQ;
            const char* reg = get_x64_register_txt(location.reg_num, size);
            if (reg == NULL) {
                LOG_ERR("無効なx64レジスタ番号です: %u", location.reg_num);
                return NULL;
            }
            len = snprintf(buffer, buffer_size, "%%%s", reg);
            break;
        }
        case VLK_Stack:
            return get_stack_slot_txt(
                memory_allocator, value_idx, buffer, buffer_size);
        default:
            LOG_ERR("IR値の保存場所が設定されていません: %u", value_idx);
            return NULL;
    }

    if (len < 0 || (size_t)len >= buffer_size) {
        LOG_ERR("IR値のオペランド文字列を生成できません");
        return NULL;
    }
    return buffer;
}

static int append_value_operand(
    struct AsmGen* output,
    const struct RegisterAllocator* allocator,
    const struct MemAllocator* memory_allocator,
    NodeIdx value_idx,
    enum InstructionType expected_type
) {
    char buffer[32];
    const char* operand = get_value_operand_txt(
        allocator, memory_allocator, value_idx, expected_type,
        buffer, sizeof(buffer));
    if (operand == NULL) {
        return -1;
    }
    return append_stack_asmcode(output, operand, strlen(operand));
}

static int get_type_suffix(
    enum InstructionType type,
    const char** suffix,
    const char** accumulator,
    const char** sign_extend
) {
    switch (type) {
        case IRT_I32:
            *suffix = "l";
            *accumulator = "%eax";
            *sign_extend = "cltd";
            return 0;
        case IRT_I64:
            *suffix = "q";
            *accumulator = "%rax";
            *sign_extend = "cqto";
            return 0;
        default:
            LOG_ERR("未対応の命令型です: %d", type);
            return -1;
    }
}

static int append_spilled_value(
    struct AsmGen* output,
    struct MemAllocator* memory_allocator,
    NodeIdx value_idx,
    NodeIdx reg_num,
    enum InstructionType type
) {
    const char* suffix;
    const char* accumulator;
    const char* sign_extend;
    if (allocate_stack_slot(memory_allocator, value_idx) == -1 ||
        get_type_suffix(type, &suffix, &accumulator, &sign_extend) == -1 ||
        append_asmcode_format(output, "\tmov%s ", suffix) == -1 ||
        append_register(output, reg_num, type) == -1 ||
        append_stack_asmcode(output, ", ", 2) == -1 ||
        append_stack_slot(output, memory_allocator, value_idx) == -1 ||
        append_stack_asmcode(output, "\n", 1) == -1) {
        return -1;
    }
    return 0;
}

static int release_value_storage(
    struct RegisterAllocator* allocator,
    struct MemAllocator* memory_allocator,
    NodeIdx value_idx
) {
    struct ValueLocation location;
    if (get_value_location(allocator, value_idx, &location) == -1) {
        LOG_ERR("IR値の保存場所を取得できません: %u", value_idx);
        return -1;
    }
    if (location.kind == VLK_Stack &&
        release_stack_slot(memory_allocator, value_idx) == -1) {
        LOG_ERR("IR値のスタックスロットを解放できません: %u", value_idx);
        return -1;
    }
    if (release_value(allocator, value_idx) == -1) {
        LOG_ERR("IR値の保存場所を解放できません: %u", value_idx);
        return -1;
    }
    return 0;
}

static int consume_value(
    struct RegisterAllocator* allocator,
    struct MemAllocator* memory_allocator,
    uint32_t* remaining_uses,
    NodeIdx value_idx
) {
    if (remaining_uses[value_idx] == 0) {
        LOG_ERR("IR値のuse数が不正です: %u", value_idx);
        return -1;
    }
    remaining_uses[value_idx]--;
    if (remaining_uses[value_idx] == 0 &&
        release_value_storage(allocator, memory_allocator, value_idx) == -1) {
        return -1;
    }
    return 0;
}

static int store_result(
    struct AsmGen* output,
    struct RegisterAllocator* allocator,
    struct MemAllocator* memory_allocator,
    NodeIdx value_idx,
    enum InstructionType type,
    const char* source,
    uint32_t* remaining_uses
) {
    NodeIdx reg_num;
    NodeIdx spilled_value;
    NodeIdx spilled_reg;
    enum InstructionType spilled_type;
    if (allocate_value_register(
            allocator, value_idx, type, &reg_num, &spilled_value,
            &spilled_reg, &spilled_type) == -1) {
        LOG_ERR("IR値のレジスタ割り当てに失敗しました: %u", value_idx);
        return -1;
    }
    if (spilled_value != UINT32_MAX &&
        append_spilled_value(
            output, memory_allocator, spilled_value,
            spilled_reg, spilled_type) == -1) {
        return -1;
    }

    const char* suffix;
    const char* accumulator;
    const char* sign_extend;
    if (get_type_suffix(type, &suffix, &accumulator, &sign_extend) == -1 ||
        append_asmcode_format(output, "\tmov%s %s, ", suffix, source) == -1) {
        return -1;
    }
    if (reg_num == UINT32_MAX) {
        if (allocate_stack_slot(memory_allocator, value_idx) == -1 ||
            append_stack_slot(output, memory_allocator, value_idx) == -1) {
            return -1;
        }
    } else if (append_register(output, reg_num, type) == -1) {
        return -1;
    }
    if (append_stack_asmcode(output, "\n", 1) == -1) {
        return -1;
    }
    if (remaining_uses[value_idx] == 0 &&
        release_value_storage(allocator, memory_allocator, value_idx) == -1) {
        return -1;
    }
    return 0;
}

static int include_value(
    NodeIdx value,
    uint64_t* max_value,
    int* has_values
) {
    return update_max_value(value, max_value, has_values);
}

static int get_value_count(
    const struct Instructions* instructions,
    uint32_t* out_value_count
) {
    uint64_t max_value = 0;
    int has_values = 0;
    for (uint32_t i = 0; i < instructions->ir_len; i++) {
        int result = 0;
        switch (instructions->kinds[i]) {
            case IRK_Label:
                continue;
            case IRK_Mov:
                result = include_value(
                    instructions->val_idx[i], &max_value, &has_values);
                break;
            case IRK_Add:
            case IRK_Sub:
            case IRK_Mul:
            case IRK_Div:
                result = include_value(
                    instructions->val_idx[i], &max_value, &has_values);
                if (result == 0) {
                    result = include_value(
                        instructions->left_idx[i], &max_value, &has_values);
                }
                if (result == 0) {
                    result = include_value(
                        instructions->right_idx[i], &max_value, &has_values);
                }
                break;
            case IRK_Ret:
                result = include_value(
                    instructions->left_idx[i], &max_value, &has_values);
                break;
            default:
                LOG_ERR("未対応のIR命令です: %d", instructions->kinds[i]);
                return -1;
        }
        if (result == -1) {
            return -1;
        }
    }
    if (!has_values) {
        *out_value_count = 0;
        return 0;
    }
    if (max_value >= UINT32_MAX) {
        LOG_ERR("IR値の数が上限を超えています");
        return -1;
    }
    *out_value_count = (uint32_t)max_value + 1;
    return 0;
}

static int add_use(
    uint32_t* remaining_uses,
    uint32_t values_len,
    NodeIdx value_idx
) {
    if (value_idx >= values_len || remaining_uses[value_idx] == UINT32_MAX) {
        LOG_ERR("IR値のuse数を記録できません: %u", value_idx);
        return -1;
    }
    remaining_uses[value_idx]++;
    return 0;
}

static int get_function_uses(
    const struct Instructions* instructions,
    uint32_t label_idx,
    uint32_t values_len,
    uint32_t* remaining_uses
) {
    if (values_len > 0) {
        memset(remaining_uses, 0, sizeof(*remaining_uses) * values_len);
    }
    for (uint32_t i = label_idx + 1;
         i < instructions->ir_len && instructions->kinds[i] != IRK_Label;
         i++) {
        int result = 0;
        switch (instructions->kinds[i]) {
            case IRK_Mov:
                break;
            case IRK_Add:
            case IRK_Sub:
            case IRK_Mul:
            case IRK_Div:
                result = add_use(
                    remaining_uses, values_len, instructions->left_idx[i]);
                if (result == 0) {
                    result = add_use(
                        remaining_uses, values_len, instructions->right_idx[i]);
                }
                break;
            case IRK_Ret:
                result = add_use(
                    remaining_uses, values_len, instructions->left_idx[i]);
                break;
            default:
                LOG_ERR("未対応のIR命令です: %d", instructions->kinds[i]);
                return -1;
        }
        if (result == -1) {
            return -1;
        }
    }
    return 0;
}

static int append_function_label(
    struct AsmGen* output,
    const char* label,
    uint64_t frame_size
) {
    static const char prologue[] = ":\n\tpushq %rbp\n\tmovq %rsp, %rbp\n";
    if (append_stack_asmcode(output, ".globl ", 7) == -1 ||
        append_stack_asmcode(output, label, strlen(label)) == -1 ||
        append_stack_asmcode(output, "\n", 1) == -1 ||
        append_stack_asmcode(output, label, strlen(label)) == -1 ||
        append_stack_asmcode(output, prologue, sizeof(prologue) - 1) == -1) {
        return -1;
    }
    if (frame_size > 0 &&
        append_asmcode_format(output, "\tsubq $%llu, %%rsp\n",
            (unsigned long long)frame_size) == -1) {
        return -1;
    }
    return 0;
}

static int append_instruction(
    struct AsmGen* output,
    const struct Instructions* ir,
    uint32_t idx,
    struct RegisterAllocator* allocator,
    struct MemAllocator* memory_allocator,
    uint32_t* remaining_uses
) {
    const enum InstructionType type = ir->types[idx];
    const NodeIdx value = ir->val_idx[idx];
    const NodeIdx left = ir->left_idx[idx];
    const NodeIdx right = ir->right_idx[idx];

    const char* suffix;
    const char* accumulator;
    const char* sign_extend;
    if (get_type_suffix(type, &suffix, &accumulator, &sign_extend) == -1) {
        return -1;
    }

    switch (ir->kinds[idx]) {
        case IRK_Mov: {
            const char* literal = str_table_get(left);
            if (literal == NULL) {
                LOG_ERR("数値リテラルのidxが無効です");
                return -1;
            }
            if (append_asmcode_format(output, "\tmov%s $", suffix) == -1 ||
                append_stack_asmcode(output, literal, strlen(literal)) == -1 ||
                append_asmcode_format(
                    output, ", %s\n", type == IRT_I32 ? "%r10d" : "%r10") == -1 ||
                store_result(
                    output, allocator, memory_allocator, value, type,
                    type == IRT_I32 ? "%r10d" : "%r10", remaining_uses) == -1) {
                return -1;
            }
            return 0;
        }
        case IRK_Add:
        case IRK_Sub:
        case IRK_Mul:
        case IRK_Div: {
            if (value == UINT32_MAX) {
                LOG_ERR("IR結果のvalue idxが無効です");
                return -1;
            }

            const int is_division = ir->kinds[idx] == IRK_Div;
            const char* work_register = is_division
                ? accumulator
                : (type == IRT_I32 ? "%r10d" : "%r10");
            if (append_asmcode_format(output, "\tmov%s ", suffix) == -1 ||
                append_value_operand(
                    output, allocator, memory_allocator, left, type) == -1 ||
                append_asmcode_format(output, ", %s\n", work_register) == -1) {
                return -1;
            }

            const char* mnemonic;
            switch (ir->kinds[idx]) {
                case IRK_Add: mnemonic = "add"; break;
                case IRK_Sub: mnemonic = "sub"; break;
                case IRK_Mul: mnemonic = "imul"; break;
                case IRK_Div:
                    mnemonic = "idiv";
                    if (append_asmcode_format(
                            output, "\t%s\n", sign_extend) == -1) {
                        return -1;
                    }
                    break;
                default: return -1;
            }
            if (append_asmcode_format(output, "\t%s%s ", mnemonic, suffix) == -1 ||
                append_value_operand(
                    output, allocator, memory_allocator, right, type) == -1) {
                return -1;
            }
            if (is_division) {
                if (append_stack_asmcode(output, "\n", 1) == -1) {
                    return -1;
                }
            } else if (append_asmcode_format(
                           output, ", %s\n", work_register) == -1) {
                return -1;
            }
            if (consume_value(
                    allocator, memory_allocator, remaining_uses, left) == -1 ||
                consume_value(
                    allocator, memory_allocator, remaining_uses, right) == -1 ||
                store_result(
                    output, allocator, memory_allocator, value, type, work_register,
                    remaining_uses) == -1) {
                return -1;
            }
            return 0;
        }
        case IRK_Ret:
            if (append_asmcode_format(output, "\tmov%s ", suffix) == -1 ||
                append_value_operand(
                    output, allocator, memory_allocator, left, type) == -1 ||
                append_asmcode_format(
                    output, ", %s\n\tleave\n\tret\n", accumulator) == -1 ||
                consume_value(
                    allocator, memory_allocator, remaining_uses, left) == -1) {
                return -1;
            }
            return 0;
        default:
            LOG_ERR("未対応のIR命令です: %d", ir->kinds[idx]);
            return -1;
    }
}

int convert_ssa_to_asmcode(
    struct AsmGen* output,
    const struct Instructions* instructions
) {
    if (output == NULL || output->asm_code == NULL ||
        output->stack_code_len > STACK_ASMCODE_CAP ||
        instructions == NULL ||
        (instructions->ir_len > 0 &&
         (instructions->kinds == NULL || instructions->types == NULL ||
          instructions->val_idx == NULL || instructions->left_idx == NULL ||
          instructions->right_idx == NULL))) {
        LOG_ERR("アセンブリ変換に必要なIRがありません");
        return -1;
    }
    if (output->emit_kind != X86_64) {
        LOG_ERR("未対応のアセンブリ形式です");
        return -1;
    }

    uint32_t values_len;
    if (get_value_count(instructions, &values_len) == -1) {
        return -1;
    }
    uint32_t* remaining_uses = NULL;
    if (values_len > 0) {
        remaining_uses = (uint32_t*)calloc(values_len, sizeof(*remaining_uses));
        if (remaining_uses == NULL) {
            LOG_ERR("IR値のuse数領域を確保できません");
            return -1;
        }
    }
    struct RegisterAllocator allocator = {0};
    if (init_register_allocator(
            &allocator, ALLOCATABLE_REGISTERS,
            (uint32_t)(sizeof(ALLOCATABLE_REGISTERS) /
                sizeof(ALLOCATABLE_REGISTERS[0])),
            values_len) == -1) {
        free(remaining_uses);
        LOG_ERR("レジスタアロケータの初期化に失敗しました");
        return -1;
    }
    struct MemAllocator memory_allocator = {0};
    if (init_mem_allocator(
            &memory_allocator, values_len, values_len) == -1) {
        del_register_allocator(&allocator);
        free(remaining_uses);
        LOG_ERR("メモリアロケータの初期化に失敗しました");
        return -1;
    }

    int result = -1;
    if (append_stack_asmcode(output, ".text\n", 6) == -1) {
        goto cleanup;
    }

    const char* current_label = NULL;
    for (uint32_t i = 0; i < instructions->ir_len; i++) {
        if (instructions->kinds[i] == IRK_Label) {
            if (instructions->types[i] != IRT_FUNC) {
                LOG_ERR("関数ラベルの命令型が不正です");
                goto cleanup;
            }
            current_label = str_table_get(instructions->left_idx[i]);
            if (current_label == NULL) {
                LOG_ERR("関数ラベルが無効です");
                goto cleanup;
            }
            reset_register_allocator(&allocator);
            reset_mem_allocator(&memory_allocator);
            if (get_function_uses(
                    instructions, i, values_len, remaining_uses) == -1) {
                goto cleanup;
            }
            uint64_t frame_size;
            if (get_frame_size(instructions, i, &frame_size) == -1 ||
                append_function_label(output, current_label, frame_size) == -1) {
                goto cleanup;
            }
        } else {
            if (current_label == NULL ||
                append_instruction(
                    output, instructions, i, &allocator, &memory_allocator,
                    remaining_uses) == -1) {
                if (current_label == NULL) {
                    LOG_ERR("関数ラベルより前にIR命令があります");
                }
                goto cleanup;
            }
        }
    }

    if (flush_stack_asmcode(output) == -1) {
        goto cleanup;
    }
    result = 0;

cleanup:
    del_mem_allocator(&memory_allocator);
    del_register_allocator(&allocator);
    free(remaining_uses);
    return result;
}
