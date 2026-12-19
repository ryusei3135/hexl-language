/*
*  コンパイラ全体で使う関数を記述するファイル
*/

#include <limits.h>

#include "common.h"


#define INIT_MAP_LEN 8


struct StrTable str_table;

// テーブルを初期化する関数
int init_str_table(void) {
    del_str_table();
    str_table.table_start = (int*)malloc(sizeof(int) * INIT_MAP_LEN);
    str_table.val_len = (int*)malloc(sizeof(int) * INIT_MAP_LEN);
    if (str_table.table_start == NULL || str_table.val_len == NULL) {
        del_str_table();
        return -1;
    }

    str_table.map_cap = INIT_MAP_LEN;
    return 0;
}

// テーブルのメモリを解放する関数
void del_str_table(void) {
    free(str_table.str);
    free(str_table.table_start);
    free(str_table.val_len);
    memset(&str_table, 0, sizeof(str_table));
}

// テーブルに新しく文字列を追加する関数
int push_str_table(const char* val, int len) {
    if (len < 0 || (len > 0 && val == NULL) ||
        str_table.table_start == NULL || str_table.val_len == NULL ||
        len == INT_MAX || str_table.str_len > INT_MAX - len - 1) {
        return -1;
    }

    // mapのメモリを拡張
    if (str_table.map_len == str_table.map_cap) {
        // 溢れたらエラーを返す
        if (str_table.map_cap > INT_MAX - INIT_MAP_LEN) {
            return -1;
        }
        int new_cap = str_table.map_cap + INIT_MAP_LEN;
        int* new_table_start = (int*)realloc(
            str_table.table_start, sizeof(int) * (size_t)new_cap);
        if (new_table_start == NULL) {
            return -1;
        }
        str_table.table_start = new_table_start;

        int* new_val_len = (int*)realloc(
            str_table.val_len, sizeof(int) * (size_t)new_cap);
        if (new_val_len == NULL) {
            return -1;
        }
        str_table.val_len = new_val_len;
        str_table.map_cap = new_cap;
    }

    // 文字列のメモリを拡張
    int new_str_len = str_table.str_len + len + 1;
    char* new_str = (char*)realloc(str_table.str, (size_t)new_str_len);
    if (new_str == NULL) {
        return -1;
    }
    str_table.str = new_str;

    // メモリにコピー
    int idx = str_table.map_len;
    str_table.table_start[idx] = str_table.str_len;
    str_table.val_len[idx] = len;
    if (len > 0) {
        memcpy(str_table.str + str_table.str_len, val, (size_t)len);
    }
    // 情報を更新
    str_table.str[str_table.str_len + len] = '\0';
    str_table.str_len = new_str_len;
    str_table.map_len++;
    return idx;
}

// 文字列を取得
const char* str_table_get(int idx) {
    if (idx < 0 || idx >= str_table.map_len) {
        return NULL;
    }
    return str_table.str + str_table.table_start[idx];
}
