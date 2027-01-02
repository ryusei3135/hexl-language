#pragma once

#include "common.h"


struct InlineCtx {
    uint32_t func_idx;
    // 戻り値が構造体ならその番号、違えば -1
    int ret_struct;
    // 構造体を返すときの書き込み先
    uint32_t dest;
    // スカラーの戻り値
    NodeIdx result;
    int returned;
    struct InlineCtx* parent;
};

extern struct InlineCtx* inline_ctx;