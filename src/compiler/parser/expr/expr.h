#pragma once

#include "node.h"
#include "parse.h"

NodeIdx parse_expr(struct Parser* self);

// `(args)`を読んで`callee`の呼び出し(CallExpr)を作る (current_tknは`(`)
NodeIdx parse_call_args(struct Parser* self, const NodeIdx callee);
// `name<int, ..>(args)` (current_tknは`<`)
NodeIdx parse_generic_call(struct Parser* self, const NodeIdx name_idx);

// `name: (params): {(expr:expr)*} {..}` を型として定義する (current_tknは本体の`{`)
// `modifiers`は修飾のノードの列で、一番内側のleftを本体に置き換える
void define_block_ty(struct Parser* self, const NodeIdx name_idx,
    const NodeIdx param_idx, const NodeIdx modifiers);

NodeIdx parse_member(struct Parser* self, const NodeIdx obj_idx, const enum NodeKind kind);

// scope.c
NodeIdx parse_struct_lit(struct Parser* self, const NodeIdx ty_idx);
int push_scope_node(struct Parser*restrict self, const struct Scopes*restrict list);
int parse_scope_expr(struct Parser* self, const NodeIdx param_idx);
void parse_scope_ty(struct Parser*restrict self, const NodeIdx name_idx, struct Scopes*restrict parent, const int top);

int parse_param_body(struct Parser* self, const NodeIdx name_idx, const NodeIdx param_idx);

// def_node.c
// `name: <T, ..>struct {..}` か `name: <T, ..>型 (args) {..}` (current_tknは`<`)
void parse_generic_def(struct Parser* self, const NodeIdx name_idx);
// `pub:` `inline:<..>`で始まる定義 (def_node.c)
int has_def_prefix(const struct Parser* self);
void parse_prefixed_def(struct Parser* self, const NodeIdx name_idx, const int allow_struct);
void make_param_node(struct Parser* self, const NodeIdx def_name_idx, const NodeIdx ret_ty_idx);

// EOFならコンパイルエラー
#define TryNullExit(p)\
    do {\
        if ((p) == NULL) {\
            LOG_ERR("ファイルの終わりに達しました");\
            exit(1);\
        }\
    } while (0)


// ret_scope.c
void ret_scope_enter(const NodeIdx block_name, const int is_func);
void ret_scope_declare(const NodeIdx name);
int ret_scope_leave(struct Parser*restrict self, struct Scopes*restrict list, const int start);
int ret_to_name(struct Parser*restrict self, struct Scopes*restrict stmts,
    const NodeIdx name, const NodeIdx value);

// label.c
// トークンを進めずに無条件の`jmp`を作る
NodeIdx add_jmp(struct Parser* self, const NodeIdx label_name_idx);
NodeIdx make_label_node(struct Parser* self, const NodeIdx def_name_idx);
NodeIdx make_scope_label_candidate(struct Parser* self, const NodeIdx name_idx);
// 今の関数のラベルのidを返す。なければ -1
int get_label_id(const struct Parser* self, const NodeIdx name_idx);
NodeIdx make_jmp_node(struct Parser* self, const NodeIdx label_name_idx);
// 今の関数の`jmp`にラベルのidを入れる
void resolve_jmps(struct Parser* self, const struct Scopes* stmts);
void clear_jmps(void);
int pending_jmp_len(void);
NodeIdx add_label(struct Parser* self, const NodeIdx def_name_idx);

// scope.c
void parse_item(struct Parser*restrict self, struct Scopes*restrict stmts, const int top, const NodeIdx block_param);
void parse_block(struct Parser*restrict self, struct Scopes*restrict stmts, const int top, const NodeIdx block_param);

// chain.c
int is_chain_call(const struct Parser* self);
void parse_chain(struct Parser*restrict self, struct Scopes*restrict out, const NodeIdx value_name);
int parse_chain_member(struct Parser* self, const NodeIdx owner, const NodeIdx name);
NodeIdx chain_arg(const NodeIdx name);

// パーサーが内部で確保したメモリの解放。`del_parser`から呼ぶ
void ret_scope_del(void);
void jmp_list_del(void);
void chain_del(void);
