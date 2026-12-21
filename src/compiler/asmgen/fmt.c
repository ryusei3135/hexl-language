/*
*  アセンブリコードを出力するさいに、ニーモニックやレジスタをフォーマットする関数
* を提供する
*/

#include "asmgen.h"
#include "ssa.h"
#include "common.h"


#define ADVANCE_BUF_LEN\
    StrLen len = strlen(buf);\
    buf_len += len - 1;\
    return len;

// irの`InstructionType`を`OpSize`に変換する関数
static enum OpSize convert_irtype_to_opsize(const enum InstructionType s) {
    switch (s) {
        case IRT_I32: return DD;
        case IRT_I64: return DQ;
        default:
            LOG_ERR("型に使えない種類");
            exit(1);
    }
}

static char convert_irtype_to_suffix(const enum InstructionType s) {
    switch (s) {
        case IRT_I32: return 'l';
        case IRT_I64: return 'q';
        default:
            LOG_ERR("型に使えない種類");
            exit(1);
    }
}

// 戻り値に生成した文字列の長さを返す
StrLen fmt_attach_size_to_mnemo(enum InstructionKind mnemo, const enum InstructionType s) {
    snprintf(buf, sizeof(char) * BUF_SIZE, "%s%c", IR_KIND_TABLE[mnemo], convert_irtype_to_suffix(s));
    ADVANCE_BUF_LEN
}

// 文字列テーブルから文字列をコピーし、ラベルのもじれつを作成する
// "label" + `:`をする
// 戻り値にbufの長さを返す
StrLen fmt_label_asmcode(const NodeIdx name_idx) {
    const char* label_name = str_table_get(name_idx);
    snprintf(buf, sizeof(char) * BUF_SIZE, "%s:\n", label_name);
    ADVANCE_BUF_LEN
}

// 数字をフォーマットする
// 例: 123 -> $123
StrLen fmt_numliteral_val(const NodeIdx idx) {
    const char* value = str_table_get(idx);
    snprintf(buf, sizeof(char) * BUF_SIZE, "$%s", value);
    ADVANCE_BUF_LEN
}

StrLen fmt_register(const char* reg_txt) {
    snprintf(buf, sizeof(char) * BUF_SIZE, "%%%s", reg_txt);
    ADVANCE_BUF_LEN;
}