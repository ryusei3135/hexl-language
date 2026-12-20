/*
*  ssaをアセンブリコードに変換する
*/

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

int convert_ssa_to_asmcode(
    struct AsmGen* self,
    const struct Instructions* ir
) {
    for (uint32_t i = 0; i < ir->ir_len; i++) {
        switch (ir->kinds[i]) {
            case IRK_Label:
                const char* label = str_table_get(ir->left_idx[i]);
                if (label == NULL) {
                    LOG_ERR("関数ラベルが無効です");
                    del_asmgen(self);
                    return -1;
                }
                if (append_stack_asmcode(self, label, strlen(label)) == -1 ||
                    append_stack_asmcode(self, ":\n", 2) == -1) {
                    del_asmgen(self);
                    return -1;
                }
                break;
            default:
                LOG_ERR("未対応のIR命令です: %d", ir->kinds[i]);
                del_asmgen(self);
                return -1;
        }
    }

    if (flush_stack_asmcode(self) == -1) {
        del_asmgen(self);
        return -1;
    }
    return 0;
}