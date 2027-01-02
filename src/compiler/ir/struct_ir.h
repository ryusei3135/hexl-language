#pragma once

#include "ir.h"

// gen_ir.c
int gen_expr(struct IR* self, const NodeIdx ty_idx, const NodeIdx node_idx, NodeIdx* out_value);

// VarTableの`var_struct`が`VAR_MUT(型)`以下ならmut変数。`var_def_idx`はスタックのbase
#define VAR_MUT(ty) (-3 - (int)(ty))
#define IS_VAR_MUT(v) ((v) <= -3)

// ポインタの型。下位8bitは最終的に指す型(InstructionType)、その上は`*`の数。0はポインタではない
#define PTR_TY(base, depth) (((uint32_t)(depth) << 8) | (uint32_t)(base))
#define PTR_BASE(ty) ((enum InstructionType)((ty) & 0xffu))
#define PTR_DEPTH(ty) ((ty) >> 8)

// struct_ir.c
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
int gen_field_get(struct IR*restrict self, const NodeIdx ty_idx, const NodeIdx node_idx, NodeIdx*restrict out_value);
int gen_value_call(struct IR*restrict self, const NodeIdx ty_idx, const NodeIdx node_idx, NodeIdx*restrict out_value);
int gen_stmt_call(struct IR* self, const NodeIdx node_idx);
// 演算子
// 型が`char`なら1
int is_char_ty(const struct Nodes* n, const NodeIdx ty_idx);
// 式そのものから決まる型で生成する(数値だけならint)
int gen_natural(struct IR* self, const NodeIdx expr, NodeIdx* out_value);
int gen_compare(struct IR*restrict self, const NodeIdx ty_idx, const NodeIdx node_idx, NodeIdx*restrict out_value);
int gen_not(struct IR*restrict self, const NodeIdx ty_idx, const NodeIdx node_idx, NodeIdx*restrict out_value);
int gen_logical(struct IR*restrict self, const NodeIdx ty_idx, const NodeIdx node_idx, NodeIdx*restrict out_value);
int gen_op_assign(struct IR* self, const NodeIdx name_idx, const NodeIdx op_idx);
int gen_deref_op_assign(struct IR* self, const NodeIdx ptr_idx, const NodeIdx op_idx);
// struct_ir.c
// `scopes`の`begin`番目がAsmBegin。オペランドの値を用意して、IRK_AsmBeginとIRK_AsmOperandを出力する
int gen_asm_begin(struct IR* self, const NodeIdx begin, const NodeIdx end);
// gen_ir.c
// inline変数の型ノード
NodeIdx inline_var_ty(const uint32_t idx);
// `jmp.e expr` のフラグを立てる命令と条件ジャンプを出す
int gen_cond_jmp(struct IR* self, const NodeIdx cond_idx, const uint32_t id, const uint32_t scope);
// 構造体に関する文なら処理して1、違えば0、エラーは負
int gen_struct_def(struct IR* self, const NodeIdx def_var_idx, const NodeIdx value_idx);
int gen_params(struct IR* self, const uint32_t func_idx, const NodeIdx ret_ty_idx);
// `self`を戻り値の書き込み先にコピーする
void gen_self_return(struct IR* self, const uint32_t self_base);

// gen_ir.c
// 型が`inline:`なら1。`inner`がNULLでなければ`inline:`を外した型を入れる
// 戻り値の型が`Self*`なら1
int is_self_ref_ty(const struct Nodes* n, NodeIdx ty_idx);
int is_inline_ty(const struct Nodes*restrict n, NodeIdx ty_idx, NodeIdx*restrict inner);
int gen_scope_expr(struct IR* self, const NodeIdx scope_node_idx, const NodeIdx ret_ty_idx);

// 展開中のinline関数
struct InlineCtx {
    uint32_t func_idx;
    // 戻り値が構造体ならその番号、違えば -1
    int ret_struct;
    // 構造体を返すときの書き込み先
    uint32_t dest;
    // スカラーの戻り値
    NodeIdx result;
    int returned;
    struct InlineCtx* parent;
};
// gen_ir.c
// 同じ本体を何度も生成する(inline展開やジェネリック)とラベルが重なるので、
// 本体を生成するたびに番号を振る。`jmp`も今の番号を使う
extern uint32_t label_scope;
extern uint32_t label_scope_count;

// 展開中でなければNULL
extern struct InlineCtx* inline_ctx;
