#pragma once

#include "common.h"



enum NodeKind: char {
    // leftにstr_tableのidx
    NumLiteral,
    Add,
    Sub,
    Mul,
    Div,

    ScopeNode,

    // 変数
    Var,
    DefVar,
    DefAllVar,
    Param,
    ParamBranch,
    NullParam,
    // 呼び出し側のブロックを挿入する位置 `a()`
    BlockParam,
    // 型
    TyName,
    NullTy,
    Ptr,
    MemStack,
    MemStatic,
    PubTy,
    // 戻り値を表す型 `ret`
    RetTy,
    // ラベルの型
    LabelTy,
    // `name: 型(引数): A: B` の修飾。戻り値の型を書いた順に包む
    // left= base ty
    // right= name idx。`{(expr:expr)*}` (呼び出し側のブロックを受け取る) のときは UINT32_MAX
    ModifierTy,
    // left= base ty
    // right= name idx
    ContrTy,
    OwnerTy,
    Label,
    Jmp,
    // 名前付きスコープがjmp先として使われるまでの仮ノード
    ScopeLabel,
    Assign,
    // `obj:name` left=objの名前, right=nameの名前 (str_table)
    FieldGet,
    // `Struct::name` left=structの名前, right=nameの名前
    PathGet,
    // `obj.method(args)` left=FieldGet, right=引数のScopeNode
    CallExpr,
    // `ret { field: value }` left=FieldInitのScopeNode
    StructLit,
    // left=フィールド名, right=値の式
    FieldInit,
    // 構造体のジェネリックの型 left=名前 (str_table), right=何番目の引数か
    Generic,
    // 型引数つきの型 `Data<int>` left=名前 (str_table), right=型引数のScopeNode
    GenericTy,
    // `name: Struct::func()` のように型を省いた定義。型は戻り値の型から決まる
    InferTy,
    // `&name` left=変数の名前 (str_table)
    AddrOf,
    // `[ptr]` の読み出し left=ポインタの式
    Deref,
    // `[ptr] = value` left=ポインタの式, right=書く値
    DerefAssign,
    // `<<` `>>`
    Shl,
    Shr,
    // `==` `<` `>` `<=` `>=`
    Eq,
    Lt,
    Gt,
    Le,
    Ge,
    // `!x` left=式
    Not,
    // `&&` `||` (左辺で決まれば右辺は評価しない)
    LogAnd,
    LogOr,
    // `name += value` left=名前 (str_table), right=演算のノード(leftは使わない, right=value)
    // `name++` は value が 1 の `name += 1`
    OpAssign,
    // `[ptr] += value` left=ポインタの式, right=OpAssignと同じ演算のノード
    DerefOpAssign,
    // `!=` `%`
    Ne,
    Mod,
    // `name: asm { "..." }` の1行 left=行の文字列 (str_table)
    InlineAsm,
    // `asm {}`の始まりと終わり
    AsmBegin,
    AsmEnd,
    // `"%1" = name` left=オペランド名 (str_table), right=VarかNumLiteralのノード
    AsmOperand,
    // `jmp.e a == b` の条件 left=式, right=`enum JmpCc` | JMP_AS_VALUE
    JmpCond,
    // `a.b().c()` の`c` left=手前のCallExpr, right=メソッドの名前 (str_table)
    ChainGet,
};

// 条件ジャンプの種類。順番はx64のオペコードの下位4bitで、`enum X64Cond`と同じ
enum JmpCc {
    CC_O, CC_NO, CC_B, CC_AE, CC_E, CC_NE, CC_BE, CC_A,
    CC_S, CC_NS, CC_P, CC_NP, CC_L, CC_GE, CC_LE, CC_G,
};
// 条件が連結の`expr`引数だけのとき。比較式でも値(0か1)として扱う
#define JMP_AS_VALUE 0x100
#define JMP_CC_MASK 0xff

struct Nodes {
    // astのノード本体
    enum NodeKind* kind;
    NodeIdx* left;
    NodeIdx* right;
    // ソース上の位置 (start, end, line)
    struct Span* span;
    // 文として`span`を設定したら1
    char* is_stmt;
    // ノードの長さとメモリの長さ
    int node_len;
    int node_cap;
};

struct Scopes {
    NodeIdx* idxs;
    int len;
    int cap;
};


// 関数の情報
struct FuncNodes {
    NodeIdx* func_name_idx;
    NodeIdx* param_idx;
    NodeIdx* ret_ty_idx;
    // body
    // nodeの種類でleftにstart, righrにendがあるから一つで十分
    NodeIdx* body_start;
    // ジェネリックの関数ならGenericノードを並べたScopeNode、違えば UINT32_MAX
    NodeIdx* generics;

    uint32_t node_len;
    uint32_t node_cap;
};


// scope
int init_scopes(struct Scopes* self);
void del_scopes(struct Scopes* self);
// ノードを追加する関数
int push_scopes(struct Scopes* n, const NodeIdx new_idx);
NodeIdx scopes_get(const struct Scopes* self, int idx);

// nodes
// 初期化する関数
int init_nodes(struct Nodes* self);
// メモリを解放する関数
void del_nodes(struct Nodes* self);
// ノードを追加する関数
// 文のノードの位置を、文の先頭から終わりまでにする
void set_stmt_span(struct Nodes* self, const NodeIdx node, struct Span first, struct Span last);
int push_nodes(struct Nodes* self, const enum NodeKind kind, NodeIdx left, NodeIdx right);

const char* get_node_kind_txt(const enum NodeKind kind);

// func_node
void del_func_nodes(struct FuncNodes* self);
int init_func_nodes(struct FuncNodes* self);
int push_func_nodes(
    struct FuncNodes* self, 
    const NodeIdx n, 
    const NodeIdx p, 
    const NodeIdx s,
    const NodeIdx ret_ty
);


// struct の定義
#define MAX_STRUCTS 32
#define MAX_FIELDS 32

struct StructField {
    NodeIdx name_idx;
    NodeIdx ty_idx;
    uint32_t offset;
    uint32_t size;
};

struct StructDefNodes {
    NodeIdx* name_idx;
    // 構造体のフィールドの情報
    struct StructField** fields;
    uint32_t* field_cap;
    uint32_t* field_len;
    // ジェネリックの構造体ならGenericノードを並べたScopeNode、違えば UINT32_MAX (FuncNodesと同じ)
    NodeIdx* generics;
    // アライメント込みのバイトサイズ
    uint32_t* size;

    int len;
    int cap;
};


void del_struct_def_node(struct StructDefNodes* self);
// 構造体の番号を返す。なければ -1
int find_struct(const struct StructDefNodes* self, const NodeIdx name_idx);
