#pragma once

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>


struct StrTable {
    char* str;
    int str_len;
    // table_startとval_lenの要素数
    int map_len;
    int map_cap;
    // 各文字列の開始位置
    int* table_start;
    // 各文字列の長さ（終端 NUL を含まない）
    int* val_len;
};


extern struct StrTable str_table;


typedef unsigned int NodeIdx;

#define LOG_ERR(fmt, ...) \
    fprintf(stderr, "[%s:%d (%s)] " fmt "\n", __FILE__, __LINE__, __func__, ##__VA_ARGS__)

int init_str_table(void);
void del_str_table(void);
int push_str_table(const char* val, int len);
const char* str_table_get(int idx);