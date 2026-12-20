/*
*  ssaをGASのx64アセンブリコードに変換する
*/

#include <limits.h>
#include <stdarg.h>

#include "asmgen.h"
#include "ssa.h"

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

static int append_stack_slot(struct AsmGen* self, NodeIdx value) {
    const uint64_t offset = ((uint64_t)value + 1) * 8;
    if (value == UINT32_MAX || offset > INT32_MAX) {
        LOG_ERR("スタックスロットのoffsetが大きすぎます");
        return -1;
    }
    return append_asmcode_format(self, "-%llu(%%rbp)",
        (unsigned long long)offset);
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

static int append_value_operand(
    struct AsmGen* output,
    const struct RegisterAllocator* allocator,
    NodeIdx value_idx,
    enum InstructionType expected_type
) {
    struct ValueLocation location;
    if (get_value_location(allocator, value_idx, &location) == -1 ||
        location.type != expected_type) {
        LOG_ERR("IR値の位置または型が無効です: %u", value_idx);
        return -1;
    }

    switch (location.kind) {
        case VLK_Register:
            return append_register(output, location.reg_num, location.type);
        case VLK_Stack:
            return append_stack_slot(output, value_idx);
        default:
            LOG_ERR("IR値の保存場所が設定されていません: %u", value_idx);
            return -1;
    }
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
    NodeIdx value_idx,
    NodeIdx reg_num,
    enum InstructionType type
) {
    const char* suffix;
    const char* accumulator;
    const char* sign_extend;
    if (get_type_suffix(type, &suffix, &accumulator, &sign_extend) == -1 ||
        append_asmcode_format(output, "\tmov%s ", suffix) == -1 ||
        append_register(output, reg_num, type) == -1 ||
        append_stack_asmcode(output, ", ", 2) == -1 ||
        append_stack_slot(output, value_idx) == -1 ||
        append_stack_asmcode(output, "\n", 1) == -1) {
        return -1;
    }
    return 0;
}

static int consume_value(
    struct RegisterAllocator* allocator,
    uint32_t* remaining_uses,
    NodeIdx value_idx
) {
    if (remaining_uses[value_idx] == 0) {
        LOG_ERR("IR値のuse数が不正です: %u", value_idx);
        return -1;
    }
    remaining_uses[value_idx]--;
    if (remaining_uses[value_idx] == 0 &&
        release_value(allocator, value_idx) == -1) {
        LOG_ERR("IR値のレジスタ解放に失敗しました: %u", value_idx);
        return -1;
    }
    return 0;
}

static int store_result(
    struct AsmGen* output,
    struct RegisterAllocator* allocator,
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
            output, spilled_value, spilled_reg, spilled_type) == -1) {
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
        if (append_stack_slot(output, value_idx) == -1) {
            return -1;
        }
    } else if (append_register(output, reg_num, type) == -1) {
        return -1;
    }
    if (append_stack_asmcode(output, "\n", 1) == -1) {
        return -1;
    }
    if (remaining_uses[value_idx] == 0 &&
        release_value(allocator, value_idx) == -1) {
        LOG_ERR("不要になったIR値を解放できません: %u", value_idx);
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
    const struct Instructions* instructions,
    uint32_t idx,
    struct RegisterAllocator* allocator,
    uint32_t* remaining_uses
) {
    const enum InstructionType type = instructions->types[idx];
    const NodeIdx value = instructions->val_idx[idx];
    const NodeIdx left = instructions->left_idx[idx];
    const NodeIdx right = instructions->right_idx[idx];

    const char* suffix;
    const char* accumulator;
    const char* sign_extend;
    if (get_type_suffix(type, &suffix, &accumulator, &sign_extend) == -1) {
        return -1;
    }

    switch (instructions->kinds[idx]) {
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
                    output, allocator, value, type,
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

            const int is_division = instructions->kinds[idx] == IRK_Div;
            const char* work_register = is_division
                ? accumulator
                : (type == IRT_I32 ? "%r10d" : "%r10");
            if (append_asmcode_format(output, "\tmov%s ", suffix) == -1 ||
                append_value_operand(output, allocator, left, type) == -1 ||
                append_asmcode_format(output, ", %s\n", work_register) == -1) {
                return -1;
            }

            const char* mnemonic;
            switch (instructions->kinds[idx]) {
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
                append_value_operand(output, allocator, right, type) == -1) {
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
            if (consume_value(allocator, remaining_uses, left) == -1 ||
                consume_value(allocator, remaining_uses, right) == -1 ||
                store_result(
                    output, allocator, value, type, work_register,
                    remaining_uses) == -1) {
                return -1;
            }
            return 0;
        }
        case IRK_Ret:
            if (append_asmcode_format(output, "\tmov%s ", suffix) == -1 ||
                append_value_operand(output, allocator, left, type) == -1 ||
                append_asmcode_format(
                    output, ", %s\n\tleave\n\tret\n", accumulator) == -1 ||
                consume_value(allocator, remaining_uses, left) == -1) {
                return -1;
            }
            return 0;
        default:
            LOG_ERR("未対応のIR命令です: %d", instructions->kinds[idx]);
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
                    output, instructions, i, &allocator,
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
    del_register_allocator(&allocator);
    free(remaining_uses);
    return result;
}
