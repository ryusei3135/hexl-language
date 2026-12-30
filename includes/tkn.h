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
    TK_Plus,
    TK_Minus,
    TK_Equal,
    TK_Slash,
    TK_Comma,
    TK_LBracket,
    TK_RBracket,
    TK_LAngleBracket,
    TK_RAngleBracket,
    TK_Dot,
    TK_Pipe,

    // `::`
    TK_ColonColon,
    TK_EqEq,
    // `&` アドレスを取る
    TK_Amp,
};

/* TknKind と同じ順序で並べること */
static const char *const TK_NAME[] = {
    "StrLiteral", "NumLiteral", "Ident", "LParen", "RParen",
    "Colon", "LBrace", "RBrace", "Asterisk", "Plus", "Minus", 
    "Equal", "Slash", "Comma", "LBracket", "RBracket", 
    "l angle bracket", "r angle bracket", "dot", "pipe",
    
    "ColonColon", "equal equal", "amp"
};

struct Tkn {
    enum TknKind kind;
    int val_idx;    /* str_table のインデックス。値がない場合は -1 */
};