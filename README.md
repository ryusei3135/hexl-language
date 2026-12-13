# 関数の定義方法
```
func: {
    ..
}
func:ty {
    ret val
}
func:(args) {
    ..
}
func:ty(args) {
    ..
}
```
# 構造体
## Ast
```
struct Ast {
    kind: Vec<AstKind>,
    left: Vec<u32>,
    right: Vec<u32>,
}
```
## StrTable
struct StrTable {
    val: String,
    map: HashMap<String, (u32, u32)>
}
## FuncMetaData
name: // StrTableの参照
param: [..]Astからの参照
body: [..]Astの中からのidx
ret_ty: Astからのidx
## AstKind
```
StrRiteal
Number,
Add,
Sub,
Mul,
Div,
/// leftにDefVarInfoのidx
/// rightにvalueのidx
DefVar,
/// leftに変数名
/// rightに型
DefVarInfo,
/// leftにvar
/// rightにvalue
Equal
/// leftにDefVarInfo
Param

/// leftに文字列テーブルのidx
/// rightに長さ
Var
/// Varと同じ
Ty
/// return文
/// leftにvalue
Ret
```

## トークン
#[derive(Debug, PartialEq, Eq)]
pub enum KeyWords {
    Ret,
}

#[derive(Debug, PartialEq, Eq)]
pub enum Tkn {
    Ident(String),
    Number(String),
    StrLiteral(String),
    KeyWord(KeyWords),
    LBrace,
    RBrace,
    LParen,
    RParen,
    Colon,
    Comma,

    Plus,
    Minus,
    Asterisk,
    Slash,
    Equal,
}