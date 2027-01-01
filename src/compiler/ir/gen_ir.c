/*
*  パーサーで作ったノードをssaに変換するメインのコード
*/

#include "ir.h"
#include "ssa.h"
#include "asmgen.h"

#include "def_tables/def_tables.h"
#include "mem_store/mem_store.h"
#include "struct_ir.h"


// `gen_expr`関数の戻り値がエラーならエラーを返す
#define TRY_GEN_EXPR(func)\
    do {\
        const int try_r_ = (func);\
        if (try_r_ < 0) {\
            return try_r_;\
        }\
    } while (0)


// VarTableの`var_struct`がこの値ならinline変数。`var_def_idx`は`inline_vars`の番号
#define VAR_INLINE (-2)

// inline変数の式と、定義した時点で見えていた変数
struct InlineVar {
    NodeIdx ty_idx;
    NodeIdx value_idx;
    struct VarTable scope;
};

static struct InlineVar* inline_vars = NULL;
static uint32_t inline_vars_len = 0;

uint32_t label_scope = 0;
uint32_t label_scope_count = 0;

// ジャンプ先のラベルを出す。型が`IRT_FUNC`の`IRK_Label`は関数の先頭
static int gen_label(struct IR* self, const NodeIdx node_idx) {
    const NodeIdx id = self->nodes->right[node_idx];
    // `{}`を複数の場所に展開する型の呼び出しでは、同じラベルが2回出る
    for (uint32_t i = 0; i < self->ssa.ir_len; i++) {
        if (self->ssa.kinds[i] == IRK_Label && self->ssa.types[i] != IRT_FUNC &&
            self->ssa.left_idx[i] == id && self->ssa.right_idx[i] == label_scope) {
            LOG_ERR("同じラベルが2回展開されました");
            return -1;
        }
    }
    if (push_ssa_ir(&self->ssa, IRK_Label, IRT_I32, UINT32_MAX, id, label_scope) < 0) {
        LOG_ERR("IR命令の追加に失敗しました");
        return -1;
    }
    return 0;
}

// `label: jmp` `label: jmp.e expr`
static int gen_jmp(struct IR* self, const NodeIdx node_idx) {
    if (inline_ctx != NULL) {
        // inline展開は`ret`で生成を打ち切るので、飛び越える流れを作れない
        LOG_ERR("inline関数の中では`jmp`を使えません");
        return -1;
    }
    const NodeIdx cond = self->nodes->left[node_idx];
    const NodeIdx id = self->nodes->right[node_idx];
    if (cond != UINT32_MAX) {
        return gen_cond_jmp(self, cond, id, label_scope);
    }
    if (push_ssa_ir(&self->ssa, IRK_Jmp, IRT_I32, UINT32_MAX, id, label_scope) < 0) {
        LOG_ERR("IR命令の追加に失敗しました");
        return -1;
    }
    return 0;
}

static int defines_value(const struct Instructions* ir, const uint32_t i) {
    switch (ir->kinds[i]) {
        case IRK_Add: case IRK_Sub: case IRK_Mul: case IRK_Div:
        case IRK_Shl: case IRK_Shr: case IRK_Eq: case IRK_Lt: case IRK_Gt: case IRK_Le: case IRK_Ge:
            case IRK_Ne: case IRK_Mod:
        case IRK_Load: case IRK_Call: case IRK_Mem:
        case IRK_Addr: case IRK_LoadPtr:
            return ir->val_idx[i] != UINT32_MAX;
        default:
            return 0;
    }
}

static int uses_value(const struct Instructions* ir, const uint32_t i, const NodeIdx val) {
    switch (ir->kinds[i]) {
        case IRK_Add: case IRK_Sub: case IRK_Mul: case IRK_Div:
        case IRK_Shl: case IRK_Shr: case IRK_Eq: case IRK_Lt: case IRK_Gt: case IRK_Le: case IRK_Ge:
            case IRK_Ne: case IRK_Mod:
            return ir->left_idx[i] == val || ir->right_idx[i] == val;
        case IRK_Ret: case IRK_Arg: case IRK_LoadPtr:
            return ir->left_idx[i] == val;
        case IRK_Mem: case IRK_Store:
            return ir->right_idx[i] == val;
        case IRK_JmpIf:
            return ir->val_idx[i] == val;
        case IRK_CmpFlags: case IRK_AddFlags: case IRK_MulFlags:
            return ir->left_idx[i] == val || ir->right_idx[i] == val;
        case IRK_StorePtr:
            return ir->val_idx[i] == val || ir->right_idx[i] == val;
        default:
            return 0;
    }
}

// 命令が触るスタック上のオブジェクト。なければUINT32_MAX
static uint32_t object_base(const struct Instructions* ir, const uint32_t i) {
    switch (ir->kinds[i]) {
        case IRK_Store: return ir->val_idx[i];
        case IRK_Load: case IRK_ArgAddr: case IRK_Addr: return ir->left_idx[i];
        default: return UINT32_MAX;
    }
}

// 前に飛ぶ`jmp`が、後で使う変数の定義を飛び越えていないか調べる
static int check_jmps(const struct IR* self, const uint32_t start) {
    const struct Instructions* ir = &self->ssa;
    for (uint32_t j = start; j < ir->ir_len; j++) {
        if (ir->kinds[j] != IRK_Jmp && ir->kinds[j] != IRK_JmpIf && ir->kinds[j] != IRK_Jcc) {
            continue;
        }
        uint32_t target = start;
        while (target < ir->ir_len && !(ir->kinds[target] == IRK_Label &&
                ir->types[target] != IRT_FUNC && ir->left_idx[target] == ir->left_idx[j] &&
                ir->right_idx[target] == ir->right_idx[j])) {
            target++;
        }
        if (target == ir->ir_len) {
            LOG_ERR("飛び先のラベルが生成されていません");
            return -1;
        }
        for (uint32_t d = j + 1; d < target; d++) {
            const uint32_t base = object_base(ir, d);
            // 構造体を返す先(sret)は呼び出し元が用意する
            int new_object = base != UINT32_MAX &&
                !(self->ret_struct >= 0 && base == (self->sret_slot | IR_INDIRECT));
            for (uint32_t p = start; p < d && new_object; p++) {
                new_object = object_base(ir, p) != base;
            }
            for (uint32_t u = target; u < ir->ir_len; u++) {
                if ((defines_value(ir, d) && uses_value(ir, u, ir->val_idx[d])) ||
                    (new_object && object_base(ir, u) == base)) {
                    LOG_ERR("`jmp`が、飛び先の後で使う変数の定義を飛び越えています");
                    return -1;
                }
            }
        }
    }
    return 0;
}

int is_inline_ty(const struct Nodes*restrict n, NodeIdx ty_idx, NodeIdx*restrict inner) {
    int found = 0;
    while (n->kind[ty_idx] == PubTy || n->kind[ty_idx] == ModifierTy) {
        if (n->kind[ty_idx] == ModifierTy && n->right[ty_idx] != UINT32_MAX &&
            strcmp(str_table_get(n->right[ty_idx]), "inline") == 0) {
            found = 1;
        }
        ty_idx = n->left[ty_idx];
    }
    if (inner != NULL) {
        *inner = ty_idx;
    }
    return found;
}

// 型が`mut:`なら1。`inner`には`mut:`を外した型を入れる
static int is_mut_ty(const struct Nodes*restrict n, const NodeIdx ty_idx, NodeIdx*restrict inner) {
    if (n->kind[ty_idx] != ModifierTy || n->right[ty_idx] == UINT32_MAX ||
        strcmp(str_table_get(n->right[ty_idx]), "mut") != 0) {
        return 0;
    }
    *inner = n->left[ty_idx];
    return 1;
}

static int define_inline_var(struct IR* self, const NodeIdx name_idx,
    const NodeIdx ty_idx, const NodeIdx value_idx) {
    const struct Nodes* nodes = self->nodes;
    enum InstructionType ty;
    if (nodes->kind[ty_idx] == Generic ? 0 :
        nodes->kind[ty_idx] != TyName || resolve_ty_name(nodes->left[ty_idx], &ty) == -1) {
        LOG_ERR("inline変数に使えない型です: %s", str_table_get(name_idx));
        return -1;
    }

    struct InlineVar* tmp = realloc(inline_vars, sizeof(*tmp) * (size_t)(inline_vars_len + 1));
    if (tmp == NULL) {
        return ErrMemAllocFailed;
    }
    inline_vars = tmp;
    struct InlineVar* var = &inline_vars[inline_vars_len];
    var->ty_idx = subst_ty(self, ty_idx);
    var->value_idx = value_idx;
    if (init_var_table(&var->scope) == ErrMemAllocFailed) {
        return ErrMemAllocFailed;
    }
    const struct VarTable* vars = self->var_table;
    for (uint32_t i = 0; i < vars->len; i++) {
        if (push_var_info(&var->scope, vars->var_name_idx[i], vars->var_def_idx[i]) == ErrMemAllocFailed) {
            return ErrMemAllocFailed;
        }
        var->scope.var_struct[i] = vars->var_struct[i];
        var->scope.var_ptr[i] = vars->var_ptr[i];
    }

    if (push_var_info(self->var_table, name_idx, inline_vars_len) == ErrMemAllocFailed) {
        return ErrMemAllocFailed;
    }
    self->var_table->var_struct[self->var_table->len - 1] = VAR_INLINE;
    inline_vars_len++;
    return 0;
}

// 参照した位置に式を展開する。名前は定義した時点のものを使う
static int expand_inline_var(struct IR*restrict self, const uint32_t idx, NodeIdx*restrict out_value) {
    // 展開中に`inline_vars`が伸びることがあるのでコピーする
    struct InlineVar var = inline_vars[idx];
    struct VarTable* caller_vars = self->var_table;
    self->var_table = &var.scope;
    const int r = gen_expr(self, var.ty_idx, var.value_idx, out_value);
    self->var_table = caller_vars;
    return r;
}

NodeIdx inline_var_ty(const uint32_t idx) {
    return inline_vars[idx].ty_idx;
}

static void del_inline_vars(void) {
    for (uint32_t i = 0; i < inline_vars_len; i++) {
        del_var_table(&inline_vars[i].scope);
    }
    free(inline_vars);
    inline_vars = NULL;
    inline_vars_len = 0;
}

static int gen_expr_node(struct IR*restrict self, const NodeIdx expr_ty_idx, const NodeIdx node_idx, NodeIdx*restrict out_value) {
    const struct Nodes* nodes = self->nodes;
    if (node_idx >= (NodeIdx)nodes->node_len) {
        LOG_ERR("ir生成中に無効なノードidxを参照しました: %u", node_idx);
        return ErrOutOfRange;
    }

    const NodeIdx ty_idx = subst_ty(self, expr_ty_idx);

    switch (nodes->kind[node_idx]) {
        case NumLiteral:
            if (self->val_idx_count == UINT32_MAX) {
                LOG_ERR("IRの値idxが上限に達しました");
                return ErrOutOfRange;
            }

            *out_value = gen_calcul_ir_node(self, IRK_Mov, ty_idx, nodes->left[node_idx], UINT32_MAX);
            return *out_value == UINT32_MAX ? -1 : 0;
        case FieldGet:
            return gen_field_get(self, ty_idx, node_idx, out_value);
        case CallExpr:
            return gen_value_call(self, ty_idx, node_idx, out_value);
        case Deref:
            return gen_deref(self, ty_idx, node_idx, out_value);
        case AddrOf:
            LOG_ERR("ポインタはここでは使えません: &%s", str_table_get(nodes->left[node_idx]));
            return -1;
        case Var:
            const int var_slot = find_var(self->var_table, nodes->left[node_idx]);
            if (var_slot >= 0 && self->var_table->var_struct[var_slot] >= 0) {
                LOG_ERR("構造体はここでは値として使えません: %s", str_table_get(nodes->left[node_idx]));
                return -1;
            }
            const NodeIdx var_def_idx = get_var_def_idx(self->var_table, nodes->left[node_idx]);
            if (var_def_idx == UINT32_MAX) {
                LOG_ERR("未定義の変数です: %s", str_table_get(nodes->left[node_idx]));
                return -1;
            }
            if (self->var_table->var_ptr[var_slot] != 0) {
                LOG_ERR("ポインタはここでは値として使えません(読むには`[%s]`): %s",
                    str_table_get(nodes->left[node_idx]), str_table_get(nodes->left[node_idx]));
                return -1;
            }
            if (self->var_table->var_struct[var_slot] == VAR_INLINE) {
                return expand_inline_var(self, var_def_idx, out_value);
            }
            if (IS_VAR_MUT(self->var_table->var_struct[var_slot])) {
                return gen_mut_load(self, ty_idx, var_slot, out_value);
            }
            // 変数はすでに値IDを持っているので、命令を増やさずそのまま使う
            *out_value = var_def_idx;
            return 0;
        case Eq: case Ne: case Lt: case Gt: case Le: case Ge:
            return gen_compare(self, ty_idx, node_idx, out_value);
        case Not:
            return gen_not(self, ty_idx, node_idx, out_value);
        case LogAnd: case LogOr:
            return gen_logical(self, ty_idx, node_idx, out_value);
        default:
            break;
    }

    enum InstructionKind ik;
    switch (nodes->kind[node_idx]) {
        case Add: ik = IRK_Add; break;
        case Sub: ik = IRK_Sub; break;
        case Mul: ik = IRK_Mul; break;
        case Div: ik = IRK_Div; break;
        case Mod: ik = IRK_Mod; break;
        case Shl: ik = IRK_Shl; break;
        case Shr: ik = IRK_Shr; break;
        default:
            LOG_ERR("IR生成に対応していないノードです: %d", nodes->kind[node_idx]);
            return -1;
    }

    NodeIdx left_value;
    NodeIdx right_value;
    TRY_GEN_EXPR(gen_expr(self, ty_idx, nodes->left[node_idx], &left_value));
    if (ik == IRK_Shl || ik == IRK_Shr) {
        // ずらすビット数は、ずらす値の型と関係ない
        TRY_GEN_EXPR(gen_natural(self, nodes->right[node_idx], &right_value));
    } else {
        TRY_GEN_EXPR(gen_expr(self, ty_idx, nodes->right[node_idx], &right_value));
    }
    if (is_char_ty(nodes, ty_idx)) {
        LOG_ERR("charの計算はできません(intかi64を使ってください)");
        return -1;
    }

    if (self->val_idx_count == UINT32_MAX) {
        LOG_ERR("IRの値idxが上限に達しました");
        return ErrOutOfRange;
    }

    *out_value = gen_calcul_ir_node(self, ik, ty_idx, left_value, right_value);
    return *out_value == UINT32_MAX ? -1 : 0;
}

// 失敗したときは、いちばん内側の式の位置を残す
int gen_expr(struct IR*restrict self, const NodeIdx expr_ty_idx, const NodeIdx node_idx, NodeIdx*restrict out_value) {
    const struct Span outer = diag_current();
    if (node_idx < (NodeIdx)self->nodes->node_len) {
        diag_set(self->nodes->span[node_idx]);
    }
    const int r = gen_expr_node(self, expr_ty_idx, node_idx, out_value);
    if (r >= 0) {
        diag_set(outer);
    }
    return r;
}

// 型の呼び出しをinline展開する
// 引数はblockの中だけで見え、blockで定義した変数は呼び出しの後も見える
static int gen_call(struct IR* self, const NodeIdx call_idx, const NodeIdx ret_ty_idx) {
    const struct Nodes* nodes = self->nodes;
    const NodeIdx args = nodes->left[call_idx];
    const NodeIdx start = nodes->left[args];
    const NodeIdx len = nodes->right[args];
    const uint32_t mark = self->var_table->len;

    // 引数の値は呼び出し元の変数だけを使うので、先にすべて計算する
    NodeIdx* values = (NodeIdx*)malloc(sizeof(NodeIdx) * (len + 1));
    if (values == NULL) {
        return ErrMemAllocFailed;
    }
    for (NodeIdx i = 0; i < len; i++) {
        const NodeIdx arg = self->scopes->idxs[start + i];
        const NodeIdx ty_idx = nodes->right[nodes->left[arg]];
        const int r = gen_expr(self, ty_idx, nodes->right[arg], &values[i]);
        if (r < 0) {
            free(values);
            return r;
        }
    }
    for (NodeIdx i = 0; i < len; i++) {
        const NodeIdx arg = self->scopes->idxs[start + i];
        if (push_var_info(self->var_table, nodes->left[nodes->left[arg]], values[i]) == ErrMemAllocFailed) {
            free(values);
            return ErrMemAllocFailed;
        }
    }
    free(values);

    const int r = gen_scope_expr(self, nodes->right[call_idx], ret_ty_idx);
    if (r < 0) {
        return r;
    }

    // 引数だけを変数の表から取り除く
    struct VarTable* vars = self->var_table;
    for (uint32_t i = mark + len; i < vars->len; i++) {
        vars->var_name_idx[i - len] = vars->var_name_idx[i];
        vars->var_def_idx[i - len] = vars->var_def_idx[i];
        vars->var_struct[i - len] = vars->var_struct[i];
        vars->var_ptr[i - len] = vars->var_ptr[i];
    }
    vars->len -= len;
    return 0;
}

// 戻り値の型が整数ならその型、それ以外は`int`
static NodeIdx block_var_ty(struct IR* self, NodeIdx ty_idx) {
    if (self->nodes->kind[ty_idx] == MemStack) {
        ty_idx = self->nodes->left[ty_idx];
    }
    ty_idx = subst_ty(self, ty_idx);
    if (self->nodes->kind[ty_idx] == TyName) {
        const char* name = str_table_get(self->nodes->left[ty_idx]);
        if (strcmp(name, "char") == 0 || strcmp(name, "int") == 0 || strcmp(name, "i64") == 0) {
            return ty_idx;
        }
    }
    const int int_name = push_str_table("int", 3);
    if (int_name < 0) {
        return UINT32_MAX;
    }
    return (NodeIdx)push_nodes(self->nodes, TyName, (NodeIdx)int_name, UINT32_MAX);
}

// `ret_ty_idx`はこのスコープを持つ関数の戻り値の型
int gen_scope_expr(struct IR* self, const NodeIdx scope_node_idx, const NodeIdx ret_ty_idx) {
    const struct Nodes* nodes = self->nodes;
    if (scope_node_idx >= (NodeIdx)nodes->node_len ||
        nodes->kind[scope_node_idx] != ScopeNode) {
        LOG_ERR("関数本体が有効なScopeNodeではありません");
        return -1;
    }

    const NodeIdx start = nodes->left[scope_node_idx];
    const NodeIdx len = nodes->right[scope_node_idx];
    if (start > (NodeIdx)self->scopes->len ||
        len > (NodeIdx)self->scopes->len - start) {
        LOG_ERR("スコープの範囲が不正です");
        return -1;
    }

    for (NodeIdx idx = start; idx < start + len; idx++) {
        const NodeIdx stmt_idx = self->scopes->idxs[idx];

        if (stmt_idx >= (NodeIdx)nodes->node_len) {
            LOG_ERR("スコープ内に無効なノードidxがあります: %u", stmt_idx);
            return ErrOutOfRange;
        }

        // inline関数は`ret`で展開を終える
        if (inline_ctx != NULL && inline_ctx->returned) {
            break;
        }

        diag_set(nodes->span[stmt_idx]);

        NodeIdx result;
        switch (nodes->kind[stmt_idx]) {
            case Label:
                if (gen_label(self, stmt_idx) < 0) {
                    return -1;
                }
                break;
            case ScopeLabel:
                break;
            case AsmBegin:
                if (gen_asm_begin(self, idx, start + len) < 0) {
                    return -1;
                }
                break;
            // `gen_asm_begin`でまとめて出力済み
            case AsmOperand:
                break;
            case AsmEnd:
                if (push_ssa_ir(&self->ssa, IRK_AsmEnd, IRT_I32, UINT32_MAX, 0, 0) < 0) {
                    LOG_ERR("IR命令の追加に失敗しました");
                    return -1;
                }
                break;
            case InlineAsm:
                if (push_ssa_ir(&self->ssa, IRK_Asm, IRT_I32, UINT32_MAX,
                        nodes->left[stmt_idx], 0) < 0) {
                    LOG_ERR("IR命令の追加に失敗しました");
                    return -1;
                }
                break;
            case Jmp:
                if (gen_jmp(self, stmt_idx) < 0) {
                    return -1;
                }
                break;
            case DefAllVar: {
                    const NodeIdx def_var_idx = nodes->left[stmt_idx];
                    if (def_var_idx >= (NodeIdx)nodes->node_len ||
                        nodes->kind[def_var_idx] != DefVar) {
                        LOG_ERR("変数定義ノードが不正です: %u", def_var_idx);
                        return ErrOutOfRange;
                    }

                    const NodeIdx ty_idx = nodes->right[def_var_idx];
                    if (ty_idx >= (NodeIdx)nodes->node_len) {
                        LOG_ERR("型ノードが不正です: %u", ty_idx);
                        return ErrOutOfRange;
                    }

                    NodeIdx inner_ty;
                    if (is_mut_ty(nodes, ty_idx, &inner_ty)) {
                        // `ret`で代入されるブロックの名前は、戻り値の型の変数
                        if (nodes->kind[inner_ty] == RetTy) {
                            inner_ty = block_var_ty(self, ret_ty_idx);
                            if (inner_ty == UINT32_MAX) {
                                return ErrMemAllocFailed;
                            }
                        }
                        const int r = gen_mut_def(self, nodes->left[def_var_idx],
                            inner_ty, nodes->right[stmt_idx]);
                        if (r < 0) {
                            return r;
                        }
                        break;
                    }
                    if (is_inline_ty(nodes, ty_idx, &inner_ty)) {
                        const int r = define_inline_var(self, nodes->left[def_var_idx],
                            inner_ty, nodes->right[stmt_idx]);
                        if (r < 0) {
                            return r;
                        }
                        break;
                    }

                    if (nodes->kind[ty_idx] == PubTy) {
                        LOG_ERR("`pub`は関数の戻り値の型にだけ使えます");
                        return -1;
                    }

                    const uint32_t ptr_ty = ptr_ty_of(self, ty_idx);
                    if (ptr_ty != 0) {
                        const int r = gen_ptr_def(self, nodes->left[def_var_idx],
                            ptr_ty, nodes->right[stmt_idx]);
                        if (r < 0) {
                            return r;
                        }
                        break;
                    }

                    // 構造体の変数の定義と、構造体を返すとき
                    const int handled = gen_struct_def(self, def_var_idx, nodes->right[stmt_idx]);
                    if (handled < 0) {
                        return handled;
                    }
                    if (handled == 1) {
                        break;
                    }

                    // `ident: ret = value` は value を関数の戻り値の型で返す
                    const int is_ret = nodes->kind[ty_idx] == RetTy;
                    // `[型]` は式を中の型で計算し、最後の値だけをスタックに置く
                    NodeIdx value_ty_idx = is_ret ? ret_ty_idx : ty_idx;
                    const int is_stack = nodes->kind[value_ty_idx] == MemStack;
                    if (is_stack) {
                        value_ty_idx = nodes->left[value_ty_idx];
                    }
                    value_ty_idx = subst_ty(self, value_ty_idx);
                    // `ret`でポインタを返す場合
                    const uint32_t ret_ptr = is_ret ? ptr_ty_of(self, value_ty_idx) : 0;
                    if (ret_ptr != 0) {
                        gen_ptr_value(self, ret_ptr, nodes->right[stmt_idx], &result);
                    } else {
                        TRY_GEN_EXPR(gen_expr(self, value_ty_idx, nodes->right[stmt_idx], &result));
                    }

                    if (is_stack && !is_ret) {
                        enum InstructionType slot_ty;
                        if (nodes->kind[value_ty_idx] != TyName ||
                            resolve_ty_name(nodes->left[value_ty_idx], &slot_ty) == -1) {
                            LOG_ERR("スタックに置けない型です");
                            return -1;
                        }
                        if (inject_stack_alloc(self, result, &result, resolve_ty_opsize(slot_ty)) < 0) {
                            return -1;
                        }
                    }

                    // 定義された変数の情報を登録
                    if (push_var_info(self->var_table, nodes->left[def_var_idx], result) == ErrMemAllocFailed) {
                        return ErrMemAllocFailed;
                    }
                
                    if (is_ret && inline_ctx != NULL) {
                        // 命令は出さず、値を呼び出し元に渡す
                        inline_ctx->result = result;
                        inline_ctx->returned = 1;
                    } else if (is_ret) {
                        // i64の関数は64bitで返す。それ以外は今まで通り32bit
                        enum InstructionType ret_ty = IRT_I32;
                        enum InstructionType declared;
                        if (nodes->kind[value_ty_idx] == TyName &&
                            resolve_ty_name(nodes->left[value_ty_idx], &declared) == 0 &&
                            declared == IRT_I64) {
                            ret_ty = IRT_I64;
                        }
                        if (ret_ptr != 0) {
                            ret_ty = IRT_I64;
                        }
                        const int r = push_ssa_ir(
                            &self->ssa, IRK_Ret, ret_ty, 0, result, 0);
                        if (r < 0) {
                            LOG_ERR("IR命令の追加に失敗しました");
                            return r;
                        }
                    }
                }
                break;
            case Assign:
                TRY_GEN_EXPR(gen_assign(self, nodes->left[stmt_idx], nodes->right[stmt_idx]));
                break;
            case DerefAssign:
                TRY_GEN_EXPR(gen_deref_assign(self, nodes->left[stmt_idx], nodes->right[stmt_idx]));
                break;
            case OpAssign:
                TRY_GEN_EXPR(gen_op_assign(self, nodes->left[stmt_idx], nodes->right[stmt_idx]));
                break;
            case DerefOpAssign:
                TRY_GEN_EXPR(gen_deref_op_assign(self, nodes->left[stmt_idx], nodes->right[stmt_idx]));
                break;
            // 戻り値を使わないメソッドの呼び出し
            case CallExpr:
                TRY_GEN_EXPR(gen_stmt_call(self, stmt_idx));
                break;
            // 文の位置の ParamBranch は型の呼び出し
            case ParamBranch:
                TRY_GEN_EXPR(gen_call(self, stmt_idx, ret_ty_idx));
                break;
            default:
                LOG_ERR("IR生成に対応していない文ノードです: %d",
                    nodes->kind[stmt_idx]);
                return -1;
        }
    }
    return 0;
}

// メソッドならその構造体の番号、違えば -1
static int method_owner(const struct IR* self, const uint32_t func_idx) {
    const char* func = str_table_get(self->func_nodes->func_name_idx[func_idx]);
    if (strchr(func, '.') == NULL) {
        return -1;
    }
    char owner[256];
    snprintf(owner, sizeof(owner), "%.*s", (int)strcspn(func, "."), func);
    const int owner_name = push_str_table(owner, (uint32_t)strlen(owner));
    return owner_name < 0 ? -1 : find_struct(self->struct_def_node, (NodeIdx)owner_name);
}

// 関数を1つ生成する。`symbol_idx`はラベルにする名前
static int gen_func(struct IR* self, const uint32_t i, const NodeIdx symbol_idx) {
    // 新しいスタックフレームを作成
    if (make_new_stack_frame(&self->ssa) == -1) {
        return -1;
    }
    // 変数は関数ごとに独立
    self->var_table->len = 0;
    self->count_stack_size = 0;
    self->ret_struct = -1;
    label_scope = label_scope_count++;
    // 引数と戻り値のエラーは、戻り値の型の位置にする
    diag_set(self->nodes->span[self->func_nodes->ret_ty_idx[i]]);
    // ラベルを生成
    const uint32_t label_idx = self->ssa.ir_len;
    if (push_ssa_ir(&self->ssa, IRK_Label, IRT_FUNC, 0, symbol_idx, 0) == -1) {
        return -1;
    }

    uint32_t result = resolve_func_ret_ty(self, i, symbol_idx);
    if ((int)result < 0) {
        return (int)result;
    }

    if (gen_params(self, i, result) < 0) {
        return -1;
    }

    if (gen_scope_expr(self, self->func_nodes->body_start[i], result) < 0) {
        return -1;
    }

    if (check_jmps(self, label_idx) < 0) {
        return -1;
    }

    // この関数のスタックサイズをラベルに記録する(x86-64 ABIに合わせて16バイト境界)
    const uint32_t objects = (self->count_stack_size + 7u) & ~7u;
    self->ssa.val_idx[label_idx] = objects;
    self->ssa.right_idx[label_idx] = (self->ssa.alloc_len + objects + 15u) & ~15u;
    // `ret`がない関数も呼び出し元に戻る
    if (self->ssa.kinds[self->ssa.ir_len - 1] != IRK_Ret &&
        self->ssa.kinds[self->ssa.ir_len - 1] != IRK_END_FUNC &&
        push_ssa_ir(&self->ssa, IRK_END_FUNC, IRT_FUNC, UINT32_MAX, 0, 0) < 0) {
        return -1;
    }
    return 0;
}

int gen_ssa_ir(struct IR* self) {
    if (self == NULL || self->nodes == NULL || self->scopes == NULL ||
        self->func_nodes == NULL) {
        LOG_ERR("self生成に必要なデータがありません");
        return -1;
    }

    // ジェネリックでない関数を生成する。この中で使われた型が具体化される
    for (uint32_t i = self->func_begin; i < self->func_nodes->node_len && i < self->func_end; i++) {
        if (self->func_nodes->generics[i] != UINT32_MAX) {
            continue;
        }
        if (is_inline_ty(self->nodes, self->func_nodes->ret_ty_idx[i], NULL)) {
            NodeIdx t = self->func_nodes->ret_ty_idx[i];
            while (self->nodes->kind[t] == ModifierTy) {
                t = self->nodes->left[t];
            }
            if (self->nodes->kind[t] == PubTy) {
                LOG_ERR("`pub`と`inline`は同時に使えません: %s",
                    str_table_get(self->func_nodes->func_name_idx[i]));
                return -1;
            }
            continue;
        }
        const int owner = method_owner(self, i);
        if (owner >= 0 && struct_generic_len(self, owner) > 0) {
            continue;
        }
        self->instance = -1;
        if (gen_func(self, i, self->func_nodes->func_name_idx[i]) < 0) {
            return -1;
        }
    }

    // 具体化した関数と、具体化した型のメソッドを生成する。生成中に具体化が増えることもある
    for (int k = self->instance_done; k < self->instance_len; k++) {
        if (self->instances[k].func_idx >= 0) {
            if (is_inline_ty(self->nodes,
                    self->func_nodes->ret_ty_idx[self->instances[k].func_idx], NULL)) {
                continue;
            }
            self->instance = k;
            if (gen_func(self, (uint32_t)self->instances[k].func_idx, self->instances[k].symbol_idx) < 0) {
                return -1;
            }
            continue;
        }
        for (uint32_t i = 0; i < self->func_nodes->node_len; i++) {
            if (method_owner(self, i) != self->instances[k].template_idx ||
                is_inline_ty(self->nodes, self->func_nodes->ret_ty_idx[i], NULL)) {
                continue;
            }
            const char* func = str_table_get(self->func_nodes->func_name_idx[i]);
            char symbol[512];
            const int len = snprintf(symbol, sizeof(symbol), "%s%s",
                str_table_get(self->struct_def_node->name_idx[self->instances[k].struct_idx]),
                strchr(func, '.'));
            const int symbol_idx = push_str_table(symbol, (uint32_t)len);
            self->instance = k;
            if (symbol_idx < 0 || gen_func(self, i, (NodeIdx)symbol_idx) < 0) {
                return -1;
            }
        }
    }
    self->instance = -1;
    del_inline_vars();
    return 0;
}
