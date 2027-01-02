/*
*  アセンブリコードを出力する際に、構造体の初期化や値の挿入を
* する関数などを定義するファイル
*/


#include "asmgen.h"
#include "asmgen_common.h"

#include <stdarg.h>


char buf[BUF_SIZE] = {0};
int buf_len = 0;
static int saved_buf_len = 0;


int append_buf_format(const char* format, ...) {
    if (format == NULL || buf_len < 0 || buf_len >= BUF_SIZE) {
        LOG_ERR("bufの追記位置または書式が不正です");
        return -1;
    }

    va_list args;
    va_start(args, format);
    const int written = vsnprintf(
        buf + buf_len,
        (size_t)(BUF_SIZE - buf_len),
        format,
        args
    );
    va_end(args);

    if (written < 0 || written >= BUF_SIZE - buf_len) {
        buf[buf_len] = '\0';
        LOG_ERR("bufがあふれた");
        return -1;
    }

    buf_len += written;
    return 0;
}

void save_buf_len(void) {
    saved_buf_len = buf_len;
}

// コピーしたら、buf_lenも前の状態に戻す
char* copy_buf_since_saved_len(void) {
    if (saved_buf_len < 0 || saved_buf_len > buf_len) {
        LOG_ERR("保存したbuf_lenが現在の長さを超えています");
        return NULL;
    }

    const size_t copy_len = (size_t)(buf_len - saved_buf_len);
    char* copy = (char*)malloc(copy_len + 1);
    if (copy == NULL) {
        LOG_ERR("buf文字列のコピー領域を確保できません");
        return NULL;
    }

    memcpy(copy, buf + saved_buf_len, copy_len);
    copy[copy_len] = '\0';
    buf_len = saved_buf_len;
    return copy;
}


int init_asmgen(struct AsmGen* self, enum EmitAsmKind kind) {
    if (self == NULL) {
        return -1;
    }

    self->emit_kind = kind;
    // アセンブリコードや機械語のコード
    self->asm_code = (char*)malloc(sizeof(char) * INIT_MALLOC_MEM_LEN);
    if (self->asm_code == NULL) {
        self->asm_code_len = 0;
        self->asm_code_cap = 0;
        self->stack_code_len = 0;
        return ErrMemAllocFailed;
    }
    self->asm_code_cap = INIT_MALLOC_MEM_LEN;
    self->asm_code_len = 0;

    // プログラムヘッダなどのバイト列
    self->hdr_code = (char*)malloc(sizeof(char) * INIT_MALLOC_MEM_LEN);
    if (self->hdr_code == NULL) {
        free(self->asm_code);
        return ErrMemAllocFailed;
    }
    self->hdr_code_cap = INIT_MALLOC_MEM_LEN;
    self->hdr_code_len = 0;

    // 機械語を生成するときに使う関数のoffset用の情報
    self->func_label_idx = (struct FuncOffData*)malloc(sizeof(struct FuncOffData) * INIT_MALLOC_MEM_LEN);
    if (self->func_label_idx == NULL) {
        free(self->asm_code);
        free(self->hdr_code);
        return ErrMemAllocFailed;
    }
    self->func_label_cap = INIT_MALLOC_MEM_LEN;
    self->func_label_len = 0;

    self->fixups = NULL;
    self->fixup_cap = 0;
    self->fixup_len = 0;
    self->static_fixups = NULL;
    self->static_fixup_cap = 0;
    self->static_fixup_len = 0;

    self->stack_code_len = 0;
    self->asm_code[0] = '\0';
    buf_len = 0;
    saved_buf_len = 0;
    buf[0] = '\0';
    return 0;
}

void del_asmgen(struct AsmGen* self) {
    if (self == NULL) {
        return;
    }
    free(self->asm_code);
    free(self->hdr_code);
    free(self->func_label_idx);
    free(self->fixups);
    free(self->static_fixups);

    self->hdr_code = NULL;
    self->func_label_idx = NULL;
    self->fixups = NULL;
    self->static_fixups = NULL;
    self->asm_code = NULL;
    self->asm_code_len = 0;
    self->asm_code_cap = 0;
    self->stack_code_len = 0;
}

int push_static_fixup(struct AsmGen* self, struct StaticFixup fixup) {
    if (self->static_fixup_len == self->static_fixup_cap) {
        const uint32_t new_cap = self->static_fixup_cap == 0 ? 16 : self->static_fixup_cap * 2;
        if (new_cap < self->static_fixup_cap) {
            return -1;
        }
        struct StaticFixup* tmp = realloc(self->static_fixups, sizeof(*tmp) * (size_t)new_cap);
        if (tmp == NULL) {
            return -1;
        }
        self->static_fixups = tmp;
        self->static_fixup_cap = new_cap;
    }
    self->static_fixups[self->static_fixup_len++] = fixup;
    return 0;
}

// 関数のidxを追加
int add_func_idx_info(struct AsmGen* self, const NodeIdx func_idx) {
    if (self->func_label_cap <= self->func_label_len) {
        uint32_t new_cap = self->func_label_cap + INIT_MALLOC_MEM_LEN;
        struct FuncOffData* tmp = (struct FuncOffData*)realloc(
            self->func_label_idx, sizeof(struct FuncOffData) * (size_t)new_cap);
        if (tmp == NULL) {
            return ErrMemAllocFailed;
        }

        self->func_label_cap = new_cap;
        self->func_label_idx = tmp;
    }

    self->func_label_idx[self->func_label_len].idx = func_idx;
    // まだヒープに移していない分も数える
    self->func_label_idx[self->func_label_len].off = self->asm_code_len + self->stack_code_len;
    self->func_label_len++;
    return 0;
}


int push_hdr_byte_code(
    struct AsmGen *restrict self,
    const char *restrict bytecode,
    StrLen len
) {
    if (self->hdr_code_cap <= self->hdr_code_len + len) {
        int new_cap = self->hdr_code_cap + INIT_MALLOC_MEM_LEN + len;
        char* tmp = (char*)realloc(self->hdr_code, new_cap);
        if (tmp == NULL) {
            // 解放は del_asmgen で行う
            return ErrMemAllocFailed;
        }

        self->hdr_code = tmp;
        self->hdr_code_cap = new_cap;
    }

    memcpy(self->hdr_code + self->hdr_code_len, bytecode, len);
    self->hdr_code_len += len;
    return 0;
}


// asm_code(生成したアセンブリコード)に文字列を挿入する関数
int push_asmcode_to_heap(struct AsmGen*restrict self, const char*restrict push_code, StrLen len) {
    if (self == NULL || self->asm_code == NULL ||
        (len > 0 && push_code == NULL) ||
        (size_t)len > SIZE_MAX - self->asm_code_len - 1) {
        return -1;
    }

    const size_t required = self->asm_code_len + (size_t)len + 1;
    size_t new_cap = self->asm_code_cap;
    while (new_cap < required) {
        if (new_cap > SIZE_MAX / 2) {
            new_cap = required;
            break;
        }
        new_cap *= 2;
    }

    char* tmp = (char*)realloc(self->asm_code, sizeof(char) * new_cap);
    if (tmp == NULL) {
        return -1;
    }
    self->asm_code = tmp;

    if (len > 0) {
        memcpy((self->asm_code + self->asm_code_len), push_code, len);
    }
    self->asm_code_len = required - 1;
    self->asm_code[self->asm_code_len] = '\0';
    self->asm_code_cap = new_cap;
    return 0;
}

// 文字列をスタックに移す、スタックから溢れたら、ヒープにコピーする
int push_asmcode_to_stack(struct AsmGen* self) {
    if (self == NULL) {
        return -1;
    }

    // stackからあふれるので、ヒープに移す、
    if (self->stack_code_len + buf_len >= STACK_ASMCODE_CAP) {
        if (push_asmcode_to_heap(self, self->stack_asmcode, self->stack_code_len) == ErrMemAllocFailed) {
            return ErrMemAllocFailed;
        }
        self->stack_code_len = 0;
    }
    memcpy(&self->stack_asmcode[self->stack_code_len], buf, buf_len);
    self->stack_code_len += buf_len;
    // bufの位置を最初に戻す
    buf_len = 0;
    saved_buf_len = 0;
    buf[0] = '\0';
    
    return 0;
}

void push_space_for_buf() {
    append_buf_format("   ");
}