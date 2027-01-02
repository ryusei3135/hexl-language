#pragma once

#include "ir.h"
#include "common.h"
#include "inline_ctx.h"


// gen_ir.c
int gen_expr(struct IR* self, const NodeIdx ty_idx, const NodeIdx node_idx, NodeIdx* out_value);

// VarTableの`var_struct`が`VAR_MUT(型)`以下ならmut変数。`var_def_idx`はスタックのbase
#define VAR_MUT(ty) (-3 - (int)(ty))
#define IS_VAR_MUT(v) ((v) <= -3)

// ポインタの型。下位8bitは最終的に指す型(InstructionType)、その上は`*`の数。0はポインタではない
#define PTR_TY(base, depth) (((uint32_t)(depth) << 8) | (uint32_t)(base))
#define PTR_BASE(ty) ((enum InstructionType)((ty) & 0xffu))
#define PTR_DEPTH(ty) ((ty) >> 8)


// System V ABI のレジスタ渡しの数
#define MAX_ARGS 6

#define FAIL(...) do { LOG_ERR(__VA_ARGS__); exit(1); } while (0)


struct Callee {
    NodeIdx name_idx;
    NodeIdx ret_ty_idx;
    NodeIdx params[MAX_ARGS];
    // 型引数を当てはめた後の引数の型
    NodeIdx param_tys[MAX_ARGS];
    int params_len;
    int has_self;
    // selfとして渡すオブジェクト
    uint32_t self_base;
    // 戻り値が構造体ならその番号、違えば -1
    int ret_struct;
    // inline展開に使う
    int is_inline;
    uint32_t func_idx;
    int instance;
    int self_def;
    // `ret`がなく`self`を返すメソッドなら1。チェーンは同じオブジェクトに続ける
    int returns_self;
};


// pointer.c
// 型ノードがポインタ(`int*`)ならその型、違えば 0
uint32_t ptr_ty_of(const struct IR* self, NodeIdx ty_idx);
// 型が`want`のポインタになる式を生成する
void gen_ptr_value(struct IR*restrict self, const uint32_t want, const NodeIdx expr, NodeIdx*restrict out_value);
int gen_ptr_def(struct IR* self, const NodeIdx name_idx, const uint32_t ptr_ty, const NodeIdx value_idx);
int gen_deref(struct IR*restrict self, const NodeIdx ty_idx, const NodeIdx node_idx, NodeIdx*restrict out_value);
int gen_deref_assign(struct IR* self, const NodeIdx ptr_idx, const NodeIdx value_idx);
int gen_mut_def(struct IR* self, const NodeIdx name_idx, const NodeIdx ty_idx, const NodeIdx value_idx);
int gen_mut_load(struct IR*restrict self, const NodeIdx ty_idx, const int slot, NodeIdx*restrict out_value);
int gen_assign(struct IR* self, const NodeIdx name_idx, const NodeIdx value_idx);
// struct.c
int gen_field_get(struct IR*restrict self, const NodeIdx ty_idx, const NodeIdx node_idx, NodeIdx*restrict out_value);
// call.c
int gen_value_call(struct IR*restrict self, const NodeIdx ty_idx, const NodeIdx node_idx, NodeIdx*restrict out_value);
int gen_stmt_call(struct IR* self, const NodeIdx node_idx);
// operator.c
// 型が`char`なら1
int is_char_ty(const struct Nodes* n, const NodeIdx ty_idx);
// 式そのものから決まる型で生成する(数値だけならint)
int gen_natural(struct IR* self, const NodeIdx expr, NodeIdx* out_value);
int gen_compare(struct IR*restrict self, const NodeIdx ty_idx, const NodeIdx node_idx, NodeIdx*restrict out_value);
int gen_not(struct IR*restrict self, const NodeIdx ty_idx, const NodeIdx node_idx, NodeIdx*restrict out_value);
int gen_logical(struct IR*restrict self, const NodeIdx ty_idx, const NodeIdx node_idx, NodeIdx*restrict out_value);
// assign_op.c
int gen_op_assign(struct IR* self, const NodeIdx name_idx, const NodeIdx op_idx);
int gen_deref_op_assign(struct IR* self, const NodeIdx ptr_idx, const NodeIdx op_idx);
// inline_asm.c
// `scopes`の`begin`番目がAsmBegin。オペランドの値を用意して、IRK_AsmBeginとIRK_AsmOperandを出力する
int gen_asm_begin(struct IR* self, const NodeIdx begin, const NodeIdx end);
// jmp_ty.c
// `jmp.e expr` のフラグを立てる命令と条件ジャンプを出す
int gen_cond_jmp(struct IR* self, const NodeIdx cond_idx, const uint32_t id, const uint32_t scope);
// struct.c
// 構造体に関する文なら処理して1、違えば0、エラーは負
int gen_struct_def(struct IR* self, const NodeIdx def_var_idx, const NodeIdx value_idx);
// param.c
int gen_params(struct IR* self, const uint32_t func_idx, const NodeIdx ret_ty_idx);
// `self`を戻り値の書き込み先にコピーする
void gen_self_return(struct IR* self, const uint32_t self_base);
// gen_ir.c
// inline変数の型ノード
NodeIdx inline_var_ty(const uint32_t idx);

// gen_ir.c
// 型が`inline:`なら1。`inner`がNULLでなければ`inline:`を外した型を入れる
// 戻り値の型が`Self*`なら1
int is_self_ref_ty(const struct Nodes* n, NodeIdx ty_idx);
int is_inline_ty(const struct Nodes*restrict n, NodeIdx ty_idx, NodeIdx*restrict inner);
int gen_scope_expr(struct IR* self, const NodeIdx scope_node_idx, const NodeIdx ret_ty_idx);


// `expected`は戻り値を受け取る構造体(なければ -1)。`Data::new()`の型引数の推論に使う
// call.c
struct Callee find_callee(struct IR* self, const NodeIdx call_idx, const int expected);


NodeIdx gen_call_ir(struct IR*restrict self, const NodeIdx call_idx, const struct Callee*restrict c, const uint32_t dest);

// gen_ir.c
// 同じ本体を何度も生成する(inline展開やジェネリック)とラベルが重なるので、
// 本体を生成するたびに番号を振る。`jmp`も今の番号を使う
extern uint32_t label_scope;
extern uint32_t label_scope_count;
