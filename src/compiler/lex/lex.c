#include <stdio.h>
#include "common.h"
#include "lex.h"


#define LEX_STORE_VAL 8


enum LexFlags {
    LF_StrLiteral,      /* 文字列リテラルの途中 */
    LF_MakeStrLiteral,  /* 閉じの " を見つけた。文字列リテラルを作る */
    LF_NONE,
};

struct Lexer {
    char* store_chr;
    struct Tkn* tkns;
    // `tkns`と同じ順番の位置の情報
    struct Span* spans;
    // 次に作るトークンの位置
    struct Span next_span;
    // 登録したファイルの番号。エラー表示に使わないときは -1
    int file;
    int tkns_len;
    int tkns_cap;
    int store_len;
    int store_cap;
    enum LexFlags lex_flags;
    enum CharType last_chr_kind;
    int line;
    int col;
    // 次のトークンの前に改行があったか
    int newline;
};

// 構造体の初期化と消去する関数
static struct Lexer lex;
// `lexer_file`で指定した、次に字句解析するファイル
static int next_file = -1;

void lexer_file(const int file) {
    next_file = file;
}

static int lex_init(void) {
    lex.tkns = (struct Tkn*)malloc(sizeof(struct Tkn) * LEX_STORE_VAL);
    lex.store_chr = (char*)malloc(sizeof(char) * LEX_STORE_VAL);
    lex.spans = (struct Span*)malloc(sizeof(struct Span) * LEX_STORE_VAL);
    if (lex.tkns == NULL || lex.store_chr == NULL || lex.spans == NULL) {
        lex_del();
        return -1;
    }
    // 複数のファイルを読むので、文字列テーブルは`del_str_table`まで引き継ぐ
    if (str_table.table_start == NULL && init_str_table() != 0) {
        lex_del();
        return -1;
    }
    lex.tkns_cap = LEX_STORE_VAL;
    lex.tkns_len = 0;

    lex.store_len = 0;
    lex.store_cap = LEX_STORE_VAL;
    lex.last_chr_kind = CT_OTHER;
    lex.lex_flags = LF_NONE;
    lex.line = 1;
    lex.col = 0;
    lex.newline = 0;
    lex.next_span = (struct Span){0};
    lex.file = next_file;
    next_file = -1;
    return 0;
}

void lex_del(void) {
    free(lex.tkns);
    free(lex.store_chr);
    free(lex.spans);
    memset(&lex, 0, sizeof(lex));
}

const struct Tkn* lex_tkns(void) {
    return lex.tkns;
}

const struct Span* lex_spans(void) {
    return lex.spans;
}

int lex_tkns_len(void) {
    return lex.tkns_len;
}

static int lex_error(const char* msg) {
    if (lex.file >= 0) {
        diag_error_at(lex.next_span, "%s", msg);
    } else {
        fprintf(stderr, "lex error: line %d, col %d: %s\n", lex.line, lex.col, msg);
    }
    return -1;
}

// lex構造体のstore_chrに文字を追加
// 成功で1、メモリ確保失敗で0
static int push_chr(const char c) {
    if (lex.store_cap <= lex.store_len) {
        char* tmp = (char*)realloc(lex.store_chr, sizeof(char)*(lex.store_cap+LEX_STORE_VAL));
        if (tmp == NULL) {
            return 0;
        }

        lex.store_chr = tmp;
        lex.store_cap += LEX_STORE_VAL;
    }
    lex.store_chr[lex.store_len] = c;
    lex.store_len++;
    return 1;
}

// lex構造体のtknsにトークンを追加
static int push_tkn(struct Tkn tkn) {
    tkn.newline_before = lex.newline;
    lex.newline = 0;
    if (lex.tkns_cap <= lex.tkns_len) {
        struct Tkn* tmp = (struct Tkn*)realloc(lex.tkns, sizeof(struct Tkn)*(lex.tkns_cap+LEX_STORE_VAL));
        if (tmp == NULL) {
            return 0;
        }

        lex.tkns = tmp;
        struct Span* spans = (struct Span*)realloc(lex.spans, sizeof(struct Span)*(lex.tkns_cap+LEX_STORE_VAL));
        if (spans == NULL) {
            return 0;
        }
        lex.spans = spans;
        lex.tkns_cap += LEX_STORE_VAL;
    }
    lex.tkns[lex.tkns_len] = tkn;
    lex.spans[lex.tkns_len] = lex.next_span;
    lex.tkns_len++;
    return 1;
}

// 記号1文字をトークン種別に変換する。対応する記号がなければ 0 を返す
static int resolve_symbol_chr(const char chr, enum TknKind* out) {
    switch (chr) {
        case '(': *out = TK_LParen;   return 1;
        case ')': *out = TK_RParen;   return 1;
        case '{': *out = TK_LBrace;   return 1;
        case '}': *out = TK_RBrace;   return 1;
        case ':': *out = TK_Colon;    return 1;
        case '.': *out = TK_Dot;      return 1;
        case '|': *out = TK_Pipe;     return 1;
        case '*': *out = TK_Asterisk; return 1;
        case '+': *out = TK_Plus;     return 1;
        case '-': *out = TK_Minus;    return 1;
        case '=': *out = TK_Equal;    return 1;
        case '/': *out = TK_Slash; return 1;
        case ',': *out = TK_Comma; return 1;
        case '[': *out = TK_LBracket; return 1;
        case ']': *out = TK_RBracket; return 1;
        case '<': *out = TK_LAngleBracket; return 1;
        case '>': *out = TK_RAngleBracket; return 1;
        case '&': *out = TK_Amp; return 1;
        case '!': *out = TK_Not; return 1;
        case '%': *out = TK_Percent; return 1;
        default:  return 0;
    }
}

// 2文字以上の記号。長いものから順に調べる
static const struct {
    const char* text;
    enum TknKind kind;
} long_symbols[] = {
    {"<<=", TK_ShlEq}, {">>=", TK_ShrEq},
    {"::", TK_ColonColon}, {"==", TK_EqEq},
    {"++", TK_PlusPlus}, {"--", TK_MinusMinus},
    {"<=", TK_Le}, {">=", TK_Ge}, {"<<", TK_Shl}, {">>", TK_Shr},
    {"+=", TK_PlusEq}, {"-=", TK_MinusEq}, {"*=", TK_StarEq}, {"/=", TK_SlashEq},
    {"&&", TK_AndAnd}, {"||", TK_OrOr}, {"!=", TK_NotEq},
};

// `s`の先頭が2文字以上の記号ならその長さ、違えば 0
static size_t match_long_symbol(const char* s, const size_t len, enum TknKind* out) {
    for (size_t i = 0; i < sizeof(long_symbols) / sizeof(long_symbols[0]); i++) {
        const size_t n = strlen(long_symbols[i].text);
        if (n <= len && memcmp(s, long_symbols[i].text, n) == 0) {
            *out = long_symbols[i].kind;
            return n;
        }
    }
    return 0;
}

// store_chr に溜まった文字を文字列テーブルに登録してトークンを作り、store_chr を空にする
// 成功で0、失敗で-1
static int make_tkn(void) {
    struct Tkn tkn;
    tkn.val_idx = -1;

    if (lex.lex_flags == LF_MakeStrLiteral) {
        tkn.kind = TK_StrLiteral;
        tkn.val_idx = push_str_table(lex.store_chr, lex.store_len);
        lex.lex_flags = LF_NONE;
        if (tkn.val_idx < 0) {
            return lex_error("out of memory");
        }
    } else {
        switch (lex.last_chr_kind) {
            case CT_ALPHA:
                tkn.kind = TK_Ident;
                if (tkn.kind == TK_Ident) {
                    tkn.val_idx = push_str_table(lex.store_chr, lex.store_len);
                }
                break;
            case CT_NUMBER:
                tkn.kind = TK_NumLiteral;
                tkn.val_idx = push_str_table(lex.store_chr, lex.store_len);
                break;
            default:
                /* 記号は1文字ずつ lexer() 側で作るので、ここには来ない */
                return lex_error("internal error: unexpected token kind");
        }
        if ((tkn.kind == TK_Ident || tkn.kind == TK_NumLiteral) &&
            tkn.val_idx < 0) {
            return lex_error("out of memory");
        }
    }

    if (!push_tkn(tkn)) {
        return lex_error("out of memory");
    }
    lex.store_len = 0;
    lex.last_chr_kind = CT_OTHER;
    return 0;
}

// 前の文字種のトークンが今の文字種で続くか
// 識別子は英字で始まり英数字と _ が続く。数値は数字だけが続く
static int is_continued(const enum CharType prev, const enum CharType cur) {
    if (prev == CT_ALPHA)  return cur == CT_ALPHA || cur == CT_NUMBER;
    if (prev == CT_NUMBER) return cur == CT_NUMBER;
    return 0;
}

// 文字列リテラル内のエスケープ文字を実際の文字にする。未対応なら -1
static int unescape_chr(const char c) {
    switch (c) {
        case 'n':  return '\n';
        case 't':  return '\t';
        case 'r':  return '\r';
        case '\\': return '\\';
        case '"':  return '"';
        default:   return -1;
    }
}

// 字句解析機のメイン
int lexer(const char* content, const size_t len) {
    if (lex.tkns != NULL) {
        lex_del();
    }
    if (lex_init() != 0) {
        return lex_error("out of memory");
    }

    for (size_t idx = 0;len > idx;idx++) {
        char current_chr = content[idx];
        enum CharType chr_kind = char_type(current_chr);

        if (current_chr == '\n') {
            // 改行の直前の識別子/数値は、改行の印を付ける前にトークンにする
            if (lex.lex_flags == LF_NONE && lex.store_len > 0 && make_tkn() != 0) return -1;
            lex.newline = 1;
            lex.line++;
            lex.col = 0;
        } else {
            lex.col++;
        }

        // 位置。`line`は改行文字を数える前の行
        const struct Span here = {(uint32_t)idx, (uint32_t)idx + 1,
            (uint32_t)(current_chr == '\n' ? lex.line - 1 : lex.line),
            lex.file < 0 ? 0 : (uint32_t)lex.file};

        // 文字列リテラルの途中。閉じの " までは文字種に関係なく store_chr に溜める
        if (lex.lex_flags == LF_StrLiteral) {
            if (current_chr == '"') {
                lex.next_span.end = here.end;
                lex.lex_flags = LF_MakeStrLiteral;
                if (make_tkn() != 0) return -1;
                continue;
            }
            if (chr_kind == CT_LINE) {
                return lex_error("newline in string literal");
            }
            if (current_chr == '\\') {
                if (++idx >= len) {
                    return lex_error("unterminated string literal");
                }
                lex.col++;
                int esc = unescape_chr(content[idx]);
                if (esc < 0) {
                    return lex_error("unknown escape sequence");
                }
                current_chr = (char)esc;
            }
            if (!push_chr(current_chr)) return lex_error("out of memory");
            continue;
        }

        // 識別子の英字として '_' も扱う
        if (current_chr == '_') {
            chr_kind = CT_ALPHA;
        }

        // 溜まっている識別子/数値が今の文字で途切れるならトークンにする
        if (lex.store_len > 0 && !is_continued(lex.last_chr_kind, chr_kind)) {
            if (make_tkn() != 0) return -1;
        }

        switch (chr_kind) {
            case CT_ALPHA:
            case CT_NUMBER:
                if (lex.store_len == 0) {
                    lex.next_span = here;
                    lex.last_chr_kind = chr_kind;   /* 先頭の文字種で全体の種別が決まる */
                }
                if (!push_chr(current_chr)) return lex_error("out of memory");
                lex.next_span.end = here.end;
                break;
            case CT_SYMBOL: {
                if (current_chr == '"') {
                    // 一回目なら文字列リテラル開始のフラグを立てる
                    // 二回目(閉じ)は上の文字列リテラル処理で make_tkn される
                    lex.next_span = here;
                    lex.lex_flags = LF_StrLiteral;
                    break;
                }
                lex.next_span = here;
                struct Tkn tkn;
                tkn.val_idx = -1;
                const size_t long_len = match_long_symbol(content + idx, len - idx, &tkn.kind);
                if (long_len > 0) {
                    idx += long_len - 1;
                    lex.col += (int)long_len - 1;
                    lex.next_span.end += (uint32_t)long_len - 1;
                } else if (!resolve_symbol_chr(current_chr, &tkn.kind)) {
                    return lex_error("unexpected symbol");
                }
                if (!push_tkn(tkn)) return lex_error("out of memory");
                break;
            }
            case CT_LINE:
            case CT_SPACE:
                break;      /* 区切りなので何もしない */
            default:
                lex.next_span = here;
                return lex_error("unexpected character");
        }
    }

    if (lex.lex_flags == LF_StrLiteral) {
        return lex_error("unterminated string literal");
    }
    // 最後に残っている識別子/数値をトークンにする
    if (lex.store_len > 0) {
        if (make_tkn() != 0) return -1;
    }
    return 0;
}
