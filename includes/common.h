#pragma once

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>


struct StrTable {
    char* str;
    uint32_t str_len;
    // table_startとval_lenの要素数
    uint32_t map_len;
    uint32_t map_cap;
    // 各文字列の開始位置
    uint32_t* table_start;
    // 各文字列の長さ（終端 NUL を含まない）
    uint32_t* val_len;
};


// 全体で使うエラーの列挙型
enum ErrResult: int {
    ErrMemAllocFailed = -1,
    ErrOutOfRange = -2,
};

extern struct StrTable str_table;


typedef unsigned int NodeIdx;


#define INIT_MALLOC_MEM_LEN (16)
// NodeIdxのメモリの再確保のコード
#define REALLOC_NODE_IDX(tmp, ptr) \
    typeof(ptr) (tmp) = _Generic((ptr), \
        NodeIdx*:  (NodeIdx*)realloc((ptr), sizeof(NodeIdx) * (size_t)new_cap), \
        NodeIdx**: (NodeIdx**)realloc((ptr), sizeof(NodeIdx*) * (size_t)new_cap), \
        int*:      (int*)realloc((ptr), sizeof(int) * (size_t)new_cap), \
        struct FuncOffData*: (struct FuncOffData*)realloc((ptr), sizeof(struct FuncOffData) * (size_t)new_cap)\
    )

#define MALLOC_NODE_IDX (NodeIdx*)malloc(sizeof(NodeIdx) * INIT_MALLOC_MEM_LEN)

#define LOG_ERR(fmt, ...) \
    fprintf(stderr, "[%s:%d (%s)] " fmt "\n", __FILE__, __LINE__, __func__, ##__VA_ARGS__)

int init_str_table(void);
void del_str_table(void);
int push_str_table(const char* val, uint32_t len);
const char* str_table_get(NodeIdx idx);