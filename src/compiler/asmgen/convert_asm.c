/*
*  ssaをGASのx64アセンブリコードに変換する
*/

#include <limits.h>
#include <stdarg.h>

#include "asmgen.h"
#include "ssa.h"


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
    uint32_t idx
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
                append_stack_asmcode(output, ", ", 2) == -1 ||
                append_stack_slot(output, value) == -1 ||
                append_stack_asmcode(output, "\n", 1) == -1) {
                return -1;
            }
            return 0;
        }
        case IRK_Add:
        case IRK_Sub:
        case IRK_Mul:
        case IRK_Div: {
            char left_slot[32];
            char right_slot[32];
            char value_slot[32];
            const uint64_t left_offset = ((uint64_t)left + 1) * 8;
            const uint64_t right_offset = ((uint64_t)right + 1) * 8;
            const uint64_t value_offset = ((uint64_t)value + 1) * 8;
            if (left == UINT32_MAX || right == UINT32_MAX ||
                value == UINT32_MAX ||
                left_offset > INT32_MAX || right_offset > INT32_MAX ||
                value_offset > INT32_MAX) {
                LOG_ERR("IR値のスタックスロットが無効です");
                return -1;
            }
            snprintf(left_slot, sizeof(left_slot), "-%llu(%%rbp)",
                (unsigned long long)left_offset);
            snprintf(right_slot, sizeof(right_slot), "-%llu(%%rbp)",
                (unsigned long long)right_offset);
            snprintf(value_slot, sizeof(value_slot), "-%llu(%%rbp)",
                (unsigned long long)value_offset);

            if (append_asmcode_format(
                    output, "\tmov%s %s, %s\n", suffix, left_slot, accumulator) == -1) {
                return -1;
            }

            const char* mnemonic;
            const int is_division = instructions->kinds[idx] == IRK_Div;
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
            if (is_division) {
                if (append_asmcode_format(
                        output, "\t%s%s %s\n", mnemonic, suffix, right_slot) == -1) {
                    return -1;
                }
            } else if (append_asmcode_format(
                           output, "\t%s%s %s, %s\n", mnemonic, suffix,
                           right_slot, accumulator) == -1) {
                return -1;
            }
            if (append_asmcode_format(
                    output, "\tmov%s %s, %s\n", suffix,
                    accumulator, value_slot) == -1) {
                return -1;
            }
            return 0;
        }
        case IRK_Ret:
            if (append_asmcode_format(output, "\tmov%s ", suffix) == -1 ||
                append_stack_slot(output, left) == -1 ||
                append_asmcode_format(
                    output, ", %s\n\tleave\n\tret\n", accumulator) == -1) {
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
    if (append_stack_asmcode(output, ".text\n", 6) == -1) {
        return -1;
    }

    const char* current_label = NULL;
    for (uint32_t i = 0; i < instructions->ir_len; i++) {
        if (instructions->kinds[i] == IRK_Label) {
            if (instructions->types[i] != IRT_FUNC) {
                LOG_ERR("関数ラベルの命令型が不正です");
                return -1;
            }
            current_label = str_table_get(instructions->left_idx[i]);
            if (current_label == NULL) {
                LOG_ERR("関数ラベルが無効です");
                return -1;
            }
            uint64_t frame_size;
            if (get_frame_size(instructions, i, &frame_size) == -1 ||
                append_function_label(output, current_label, frame_size) == -1) {
                return -1;
            }
        } else {
            if (current_label == NULL ||
                append_instruction(output, instructions, i) == -1) {
                if (current_label == NULL) {
                    LOG_ERR("関数ラベルより前にIR命令があります");
                }
                return -1;
            }
        }
    }

    if (flush_stack_asmcode(output) == -1) {
        return -1;
    }
    return 0;
}
