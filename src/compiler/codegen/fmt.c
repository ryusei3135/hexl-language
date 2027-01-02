/*
*  アセンブリコードを出力するさいに、ニーモニックやレジスタをフォーマットする関数
* を提供する
*/

#include "asmgen.h"
#include "ssa.h"
#include "common.h"
#include "asmgen_common.h"


// irの`InstructionType`を`OpSize`に変換する関数
enum OpSize convert_irtype_to_opsize(const enum InstructionType s) {
    switch (s) {
        case IRT_I8: return DB;
        case IRT_I16: return DW;
        case IRT_U16: return DW;
        case IRT_I32: return DD;
        case IRT_I64: return DQ;
        case IRT_U32: return DD;
        case IRT_U64: return DQ;
        default:
            LOG_ERR("型に使えない種類");
            exit(1);
    }
}

char convert_irtype_to_suffix(const enum InstructionType s) {
    switch (s) {
        case IRT_I8: return 'b';
        case IRT_I16: return 'w';
        case IRT_U16: return 'w';
        case IRT_I32: return 'l';
        case IRT_I64: return 'q';
        case IRT_U32: return 'l';
        case IRT_U64: return 'q';
        default:
            LOG_ERR("型に使えない種類");
            exit(1);
    }
}

// 戻り値に生成した文字列の長さを返す
// 自動で、bufに積む
int fmt_attach_size_to_mnemo(enum InstructionKind mnemo, const enum InstructionType s) {
    if (append_buf_format("%s%c", x64_mnemonic_map[mnemo], convert_irtype_to_suffix(s)) == -1) {
        return -1;
    }
    return 0;
}

// 生成したものを変えす
// 自動で、bufに積む
const char* get_fmt_attach_size_to_mnemo(enum InstructionKind mnemo, const enum InstructionType s) {
    const int start = buf_len;
    if (append_buf_format("%s%c", x64_mnemonic_map[mnemo], convert_irtype_to_suffix(s)) == -1) {
        return NULL;
    }
    return &buf[start];
}

// 文字列テーブルから文字列をコピーし、ラベルのもじれつを作成する
// "label" + `:`をする
// 戻り値にbufの長さを返す
void fmt_label_asmcode(const NodeIdx name_idx) {
    const char* label_name = str_table_get(name_idx);
    append_buf_format("%s:\n", label_name);
}

// 数字をフォーマットする
// 例: 123 -> $123
void fmt_numliteral_val(const NodeIdx idx) {
    const char* value = str_table_get(idx);
    append_buf_format("$%s", value);
}

void fmt_register(const int reg_idx) {
    append_buf_format("%%%s", x64_register_map[reg_idx]);
}