/*
*  トークンを進める、取得するなどの処理を提供する関数のファイル
*/

#include "parse.h"


const struct Tkn* next_tkn(struct Parser* self) {
    self->idx++;
    if (self->idx >= self->tkns_len) {
        return NULL;
    }
    return &self->tkns[self->idx];
}

const struct Tkn* current_tkn(const struct Parser* self) {
    if (self->idx >= self->tkns_len) {
        LOG_ERR("tkn EOF");
        return NULL;
    }
    return &self->tkns[self->idx];
}

// ただトークンを進めるだけの関数
int advance_tkn(struct Parser* self) {
    self->idx++;
    if (self->idx >= self->tkns_len) {
        return -1;
    }
    return 0;
}

const struct Tkn* peek_tkn(const struct Parser* self) {
    if (self->idx + 1 >= self->tkns_len) {
        return NULL;
    }
    return &self->tkns[self->idx + 1];
}

int back_tkn(struct Parser* self) {
    self->idx--;
    return 0;
}