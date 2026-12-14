#pragma once




enum TknKind {
    TK_StrLiteral,
    TK_NumLiteral,
    TK_Ident,
    TK_LParen,
    TK_RParen,
    TK_Colon,
    TK_LBrace,
    TK_RBrace,
    TK_Asterisk,

    TK_RET,
};

/* TknKind と同じ順序で並べること */
static const char *const TK_NAME[] = {
    "StrLiteral", "NumLiteral", "Ident", "LParen", "RParen",
    "Colon", "LBrace", "RBrace", "Asterisk", "RET"
};

struct Tkn {
    enum TknKind kind;
    char* val;      /* Ident / NumLiteral / StrLiteral のみ（NUL終端）。他は NULL */
};