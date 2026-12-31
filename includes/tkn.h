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

    // `++` `--`
    TK_PlusPlus,
    TK_MinusMinus,
    // `<=` `>=` `<<` `>>`
    TK_Le,
    TK_Ge,
    TK_Shl,
    TK_Shr,
    // `+=` `-=` `*=` `/=` `<<=` `>>=`
    TK_PlusEq,
    TK_MinusEq,
    TK_StarEq,
    TK_SlashEq,
    TK_ShlEq,
    TK_ShrEq,
    // `!` `&&` `||`
    TK_Not,
    TK_AndAnd,
    TK_OrOr,
    // `!=` `%`
    TK_NotEq,
    TK_Percent,
};

/* TknKind と同じ順序で並べること */
static const char *const TK_NAME[] = {
    "StrLiteral", "NumLiteral", "Ident", "LParen", "RParen",
    "Colon", "LBrace", "RBrace", "Asterisk", "Plus", "Minus", 
    "Equal", "Slash", "Comma", "LBracket", "RBracket", 
    "l angle bracket", "r angle bracket", "dot", "pipe",
    
    "ColonColon", "equal equal", "amp",
    "++", "--", "<=", ">=", "<<", ">>",
    "+=", "-=", "*=", "/=", "<<=", ">>=",
    "!", "&&", "||",
    "!=", "%"
};

struct Tkn {
    enum TknKind kind;
    int val_idx;    /* str_table のインデックス。値がない場合は -1 */
    int newline_before;    /* 直前のトークンとの間に改行があれば 1 */
};