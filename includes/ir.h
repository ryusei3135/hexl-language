#pragma once

#include "ssa.h"
#include "node.h"


#define MAX_GENERICS 8

// 型引数を当てはめて作った構造体か関数
struct Instance {
    // 作った構造体と、元のジェネリックの構造体の番号。関数のときは -1
    int struct_idx;
    int template_idx;
    // 元のジェネリックの関数の番号と、作った関数の名前。構造体のときは -1 と 0
    int func_idx;
    NodeIdx symbol_idx;
    // 型引数の型ノード(TyName)
    NodeIdx args[MAX_GENERICS];
};

struct IR {
    struct Instructions ssa;
    // パーサーで作ったノードとスコープの情報
    struct Nodes* nodes;
    struct Scopes* scopes;
    struct FuncNodes* func_nodes;
    // ir/def_tables/def_var.hで定義
    struct VarTable* var_table;
    struct StructDefNodes* struct_def_node;

    uint32_t val_idx_count;
    // 関数内の構造体などに使うバイト数
    uint32_t count_stack_size;
    // 構造体を返す関数の、構造体の番号(なければ -1)と戻り値の書き込み先
    int ret_struct;
    // 生成中のメソッドが`Self*`を返すなら`self`の場所、違えば UINT32_MAX
    uint32_t self_ref_base;
    uint32_t sret_slot;

    // 静的領域に割り当てたバイト数
    uint32_t static_sizes;

    struct Instance* instances;
    int instance_len;
    int instance_cap;
    // メソッドを生成中の具体化(instancesの中の位置)。なければ -1
    int instance;

    // このIRで生成する関数の範囲 [func_begin, func_end)。1ファイルごとに分ける
    uint32_t func_begin;
    uint32_t func_end;
    // 他のファイルで生成済みの具体化の数
    int instance_done;
};


// ここで、パーサーで作った情報はすべて解放する
void del_IR(struct IR* ir);
// パーサーの情報と`instances`は残して、1ファイル分のIRだけを解放する
void del_IR_unit(struct IR* ir);
int init_IR(struct IR*restrict ir, struct Nodes*restrict n, struct Scopes*restrict s, struct FuncNodes*restrict f, struct StructDefNodes*restrict sn);
int gen_ssa_ir(struct IR* ir);
int make_new_stack_frame(struct Instructions* self);
int push_global_def(struct Instructions* self, const NodeIdx def_idx);
int get_stack_frame_idx(struct Instructions* self, const enum OpSize new_size);

// resolve_ty.c
int resolve_ty_byte(const enum OpSize s);
// 型の名前から型を調べる。整数の型でなければ -1
int find_scalar_ty(const char* name, enum InstructionType* out_ty);
const char* scalar_ty_name(const enum InstructionType ty);
int is_unsigned_ty(const enum InstructionType ty);
// 型の名前のバイトサイズ。整数の型でなければ 0
uint32_t scalar_ty_size(const char* name);
// 数値リテラルを読む。`i64`を超える正の数は、同じビット列の値になる
int64_t parse_literal(const char* text);
enum OpSize resolve_ty_opsize(const enum InstructionType ty);
NodeIdx gen_calcul_ir_node(
    struct IR* self, 
    const enum InstructionKind k, 
    const NodeIdx ty_idx,
    const NodeIdx left,
    const NodeIdx right
);
NodeIdx resolve_func_ret_ty(struct IR* self, const NodeIdx idx, const NodeIdx symbol_idx);

// generic_ir.c
NodeIdx subst_ty(const struct IR* self, const NodeIdx ty_idx);
int find_instance(const struct IR* self, const int struct_idx);
int current_instance_of(const struct IR* self, const int template_idx);
// 構造体のジェネリックの数。ジェネリックでなければ 0
uint32_t struct_generic_len(const struct IR* self, const int struct_idx);
int resolve_struct_ty(struct IR* self, NodeIdx ty_idx);
// `func<int>`を具体化して、instancesの中の位置を返す
int instantiate_func(struct IR* self, const NodeIdx callee_idx);