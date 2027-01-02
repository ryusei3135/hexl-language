#include "parse.h"
#include "expr.h"


// `(expr:expr)*` と `a()` の差し込み位置は、それぞれ NullParam と BlockParam で表す
static void parse_call(struct Parser* self, const NodeIdx name_idx, struct Scopes* stmts);

static void expect_tkn(struct Parser* self, const enum TknKind kind) {
    const struct Tkn* token = current_tkn(self);
    TryNullExit(token);
    if (token->kind != kind) {
        LOG_ERR("%s がありません -> %s", TK_NAME[kind], TK_NAME[token->kind]);
        exit(1);
    }
    advance_tkn(self);
}

static void append(struct Scopes* list, const NodeIdx node) {
    if (push_scopes(list, node) < 0) {
        exit(1);
    }
}

static int has_hole(const struct Parser*restrict self, const struct Scopes*restrict list) {
    for (int i = 0; i < list->len; i++) {
        if (self->nodes.kind[list->idxs[i]] == NullParam) {
            return 1;
        }
    }
    return 0;
}

static void expect_expr_word(struct Parser* self) {
    const struct Tkn* token = current_tkn(self);
    TryNullExit(token);
    if (token->kind != TK_Ident || strcmp(str_table_get(token->val_idx), "expr") != 0) {
        LOG_ERR("差し込み位置は `(expr:expr)*` と書きます");
        exit(1);
    }
    advance_tkn(self);
}

// `(expr:expr)*`
static void parse_hole(struct Parser*restrict self, struct Scopes*restrict stmts) {
    expect_tkn(self, TK_LParen);
    expect_expr_word(self);
    expect_tkn(self, TK_Colon);
    expect_expr_word(self);
    expect_tkn(self, TK_RParen);
    expect_tkn(self, TK_Asterisk);
    append(stmts, (NodeIdx)push_nodes(&self->nodes, NullParam, 0, 0));
}

// `{ field: value ... }` (current_tknは`{`)
// `ty_idx`は`Data<int>{}`の型。`ret {}`は関数の戻り値の型から決まるので UINT32_MAX
NodeIdx parse_struct_lit(struct Parser* self, const NodeIdx ty_idx) {
    expect_tkn(self, TK_LBrace);
    struct Scopes fields;
    if (init_scopes(&fields) == -1) {
        exit(1);
    }
    for (;;) {
        const struct Tkn* token = current_tkn(self);
        TryNull(token);
        if (token->kind == TK_RBrace) {
            advance_tkn(self);
            break;
        }
        if (token->kind != TK_Ident) {
            LOG_ERR("フィールド名が必要です %s", TK_NAME[token->kind]);
            exit(1);
        }
        const NodeIdx field = token->val_idx;
        advance_tkn(self);
        expect_tkn(self, TK_Colon);
        const NodeIdx value = parse_expr(self);
        if (value == UINT32_MAX) {
            exit(1);
        }
        append(&fields, (NodeIdx)push_nodes(&self->nodes, FieldInit, field, value));
    }
    const int list = push_scope_node(self, &fields);
    del_scopes(&fields);
    return (NodeIdx)push_nodes(&self->nodes, StructLit, (NodeIdx)list, ty_idx);
}

static void append_def(struct Parser*restrict self, struct Scopes*restrict stmts,
    const NodeIdx name_idx, const NodeIdx ty_idx, const NodeIdx val_idx) {
    if (val_idx == UINT32_MAX) {
        exit(1);
    }
    const int def_idx = push_nodes(&self->nodes, DefVar, name_idx, ty_idx);
    // 変数の型と名前のセットと、値のidxがセットになったノード
    append(stmts, (NodeIdx)push_nodes(&self->nodes, DefAllVar, def_idx, val_idx));
    // `ret`の名前は変数として数えない(`_: ret 1`を何度も書ける)
    if (self->nodes.kind[ty_idx] != RetTy) {
        ret_scope_declare(name_idx);
    }
}

// `+=` などと `++` `--` が使う演算。違えば 0
static int compound_op(const enum TknKind tkn, enum NodeKind* op) {
    switch (tkn) {
        case TK_PlusEq: case TK_PlusPlus: *op = Add; return 1;
        case TK_MinusEq: case TK_MinusMinus: *op = Sub; return 1;
        case TK_StarEq: *op = Mul; return 1;
        case TK_SlashEq: *op = Div; return 1;
        case TK_ShlEq: *op = Shl; return 1;
        case TK_ShrEq: *op = Shr; return 1;
        default: return 0;
    }
}

static NodeIdx one_literal(struct Parser* self) {
    const int one = push_str_table("1", 1);
    if (one < 0) {
        LOG_ERR("メモリの確保に失敗しました");
        exit(1);
    }
    return (NodeIdx)push_nodes(&self->nodes, NumLiteral, (NodeIdx)one, UINT32_MAX);
}

// 代入先が名前なら`name`、`[ptr]`なら`ptr`を渡し、使わない方は UINT32_MAX
static void append_op_assign(struct Parser*restrict self, struct Scopes*restrict stmts,
    const NodeIdx name, const NodeIdx ptr, const enum NodeKind op, const NodeIdx value) {
    if (value == UINT32_MAX) {
        exit(1);
    }
    const NodeIdx op_node = (NodeIdx)push_nodes(&self->nodes, op, UINT32_MAX, value);
    const NodeIdx node = ptr == UINT32_MAX
        ? (NodeIdx)push_nodes(&self->nodes, OpAssign, name, op_node)
        : (NodeIdx)push_nodes(&self->nodes, DerefOpAssign, ptr, op_node);
    append(stmts, node);
}

// `[ptr]` の式を読む (current_tknは`[`)
static NodeIdx parse_deref_target(struct Parser* self) {
    expect_tkn(self, TK_LBracket);
    const NodeIdx ptr = parse_expr(self);
    if (ptr == UINT32_MAX) {
        exit(1);
    }
    expect_tkn(self, TK_RBracket);
    return ptr;
}

// `++name` `--name` `++[ptr]` `--[ptr]`
static void parse_prefix_op(struct Parser*restrict self, struct Scopes*restrict stmts) {
    enum NodeKind op;
    compound_op(GET_TKN_KIND(self), &op);
    advance_tkn(self);
    const struct Tkn* token = current_tkn(self);
    TryNullExit(token);
    if (token->kind == TK_LBracket) {
        const NodeIdx ptr = parse_deref_target(self);
        append_op_assign(self, stmts, UINT32_MAX, ptr, op, one_literal(self));
        return;
    }
    if (token->kind != TK_Ident) {
        LOG_ERR("`++`と`--`は変数か`[ptr]`に使います %s", TK_NAME[token->kind]);
        exit(1);
    }
    const NodeIdx name = token->val_idx;
    advance_tkn(self);
    append_op_assign(self, stmts, name, UINT32_MAX, op, one_literal(self));
}

// `"%1"`のようなオペランドの名前なら1
static int is_asm_operand_name(const char* s) {
    if (s[0] != '%' || s[1] == '\0') {
        return 0;
    }
    for (s++; *s != '\0'; s++) {
        if (*s < '0' || *s > '9') {
            return 0;
        }
    }
    return 1;
}

// `asm { "..." "%1" = name }` (current_tknは`asm`)。
// AsmBegin、1行ごとのInlineAsmとオペランドごとのAsmOperand、AsmEndを追加する
static void parse_inline_asm(struct Parser*restrict self, struct Scopes*restrict stmts) {
    advance_tkn(self);
    expect_tkn(self, TK_LBrace);
    append(stmts, (NodeIdx)push_nodes(&self->nodes, AsmBegin, UINT32_MAX, UINT32_MAX));
    for (;;) {
        const struct Tkn* token = current_tkn(self);
        TryNullExit(token);
        if (token->kind == TK_RBrace) {
            advance_tkn(self);
            append(stmts, (NodeIdx)push_nodes(&self->nodes, AsmEnd, UINT32_MAX, UINT32_MAX));
            return;
        }
        if (token->kind != TK_StrLiteral) {
            LOG_ERR("`asm{}`の中には文字列だけを書けます %s", TK_NAME[token->kind]);
            exit(1);
        }
        const NodeIdx text = (NodeIdx)token->val_idx;
        advance_tkn(self);
        token = current_tkn(self);
        TryNullExit(token);
        if (token->kind != TK_Equal) {
            append(stmts, (NodeIdx)push_nodes(&self->nodes, InlineAsm, text, UINT32_MAX));
            continue;
        }
        if (!is_asm_operand_name(str_table_get(text))) {
            LOG_ERR("オペランドの名前は`%%1`のように`%%`と数字で書きます: %s", str_table_get(text));
            exit(1);
        }
        advance_tkn(self);
        token = current_tkn(self);
        TryNullExit(token);
        const int negative = token->kind == TK_Minus;
        if (negative) {
            advance_tkn(self);
            token = current_tkn(self);
            TryNullExit(token);
        }
        if (token->kind != TK_NumLiteral && (negative || token->kind != TK_Ident)) {
            LOG_ERR("`%s =`の右には変数名か数値を書きます", str_table_get(text));
            exit(1);
        }
        NodeIdx value = (NodeIdx)token->val_idx;
        if (negative) {
            char digits[32];
            const int n = snprintf(digits, sizeof(digits), "-%s", str_table_get(value));
            const int str = n < (int)sizeof(digits) ? push_str_table(digits, (uint32_t)n) : -1;
            if (str < 0) {
                LOG_ERR("数値が長すぎます");
                exit(1);
            }
            value = (NodeIdx)str;
        }
        const NodeIdx var = (NodeIdx)push_nodes(&self->nodes,
            token->kind == TK_Ident ? Var : NumLiteral, value, UINT32_MAX);
        append(stmts, (NodeIdx)push_nodes(&self->nodes, AsmOperand, text, var));
        advance_tkn(self);
    }
}

// `{}`の中の1項目を読んで`stmts`に追加する
// `top`が真ならトップレベルの`{}`の中で、関数も定義できる
static void parse_item_body(struct Parser*restrict self, struct Scopes*restrict stmts, const int top, const NodeIdx block_param) {
    const struct Tkn* token = current_tkn(self);
    TryNullExit(token);
    if (token->kind == TK_LParen) {
        parse_hole(self, stmts);
        return;
    }
    // `[ptr] = value` `[ptr] += value` `[ptr]++`
    if (!top && token->kind == TK_LBracket) {
        const NodeIdx ptr = parse_deref_target(self);
        token = current_tkn(self);
        TryNullExit(token);
        enum NodeKind op;
        if (compound_op(token->kind, &op)) {
            const int step = token->kind == TK_PlusPlus || token->kind == TK_MinusMinus;
            advance_tkn(self);
            append_op_assign(self, stmts, UINT32_MAX, ptr, op,
                step ? one_literal(self) : parse_expr(self));
            return;
        }
        expect_tkn(self, TK_Equal);
        const NodeIdx value = parse_expr(self);
        if (value == UINT32_MAX) {
            exit(1);
        }
        append(stmts, (NodeIdx)push_nodes(&self->nodes, DerefAssign, ptr, value));
        return;
    }
    if (!top && (token->kind == TK_PlusPlus || token->kind == TK_MinusMinus)) {
        parse_prefix_op(self, stmts);
        return;
    }
    if (token->kind != TK_Ident) {
        LOG_ERR("対応していないトークン %s", TK_NAME[token->kind]);
        exit(1);
    }
    NodeIdx name_idx = token->val_idx;

    // `ret self` は `_: ret self` と同じ
    const struct Tkn* ret_value = peek_tkn(self);
    if (!top && ret_value != NULL && ret_value->kind == TK_Ident &&
        strcmp(str_table_get(name_idx), "ret") == 0 &&
        strcmp(str_table_get(ret_value->val_idx), "self") == 0) {
        advance_tkn(self);
        const int unused = push_str_table("_", 1);
        const NodeIdx ret_ty = (NodeIdx)push_nodes(&self->nodes, RetTy, 0, 0);
        append_def(self, stmts, (NodeIdx)unused, ret_ty, parse_expr(self));
        return;
    }
    // `Self::func()`
    if (strcmp(str_table_get(name_idx), "Self") == 0) {
        name_idx = resolve_self_name(self, name_idx);
    }

    // `S::if(..) {..}: else {..}`
    if (!top && is_chain_call(self)) {
        parse_chain(self, stmts, UINT32_MAX);
        return;
    }

    token = next_tkn(self);
    TryNullExit(token);
    if (block_param != UINT32_MAX && token->kind == TK_LParen &&
        strcmp(str_table_get(name_idx), str_table_get(block_param)) == 0 &&
        peek_tkn(self) != NULL && peek_tkn(self)->kind == TK_RParen) {
        expect_tkn(self, TK_LParen);
        expect_tkn(self, TK_RParen);
        append(stmts, (NodeIdx)push_nodes(&self->nodes, BlockParam, 0, 0));
        return;
    }
    // `func<int>()` 戻り値を使わない呼び出し
    if (!top && token->kind == TK_LAngleBracket) {
        append(stmts, parse_generic_call(self, name_idx));
        return;
    }
    // `name(...) {...}` は型の呼び出し
    if (token->kind == TK_LParen) {
        parse_call(self, name_idx, stmts);
        return;
    }
    // `Struct::func()` 戻り値を使わない呼び出し
    if (!top && token->kind == TK_ColonColon) {
        advance_tkn(self);
        append(stmts, parse_member(self, name_idx, PathGet));
        return;
    }
    // `obj.method()` 戻り値を使わない呼び出し
    if (!top && token->kind == TK_Dot) {
        advance_tkn(self);
        const struct Tkn* paren = peek_tkn(self);
        if (paren == NULL || paren->kind != TK_LParen) {
            LOG_ERR("文として書けるのは`obj.method()`の呼び出しだけです: %s",
                str_table_get(name_idx));
            exit(1);
        }
        append(stmts, parse_member(self, name_idx, FieldGet));
        return;
    }
    // `name = value` 再代入
    if (!top && token->kind == TK_Equal) {
        advance_tkn(self);
        const NodeIdx value = parse_expr(self);
        if (value == UINT32_MAX) {
            exit(1);
        }
        append(stmts, (NodeIdx)push_nodes(&self->nodes, Assign, name_idx, value));
        return;
    }
    // `name += value` `name++`
    enum NodeKind op;
    if (!top && compound_op(token->kind, &op)) {
        const int step = token->kind == TK_PlusPlus || token->kind == TK_MinusMinus;
        advance_tkn(self);
        append_op_assign(self, stmts, name_idx, UINT32_MAX, op,
            step ? one_literal(self) : parse_expr(self));
        return;
    }
    expect_tkn(self, TK_Colon);
    token = current_tkn(self);
    TryNullExit(token);

    // `val: S::if(..) {..}: else {..}` 中の`val: ret value`で`val`に値を入れる
    if (!top && is_chain_call(self)) {
        parse_chain(self, stmts, name_idx);
        return;
    }

    // `name:pub:inline:<T>T(..)`
    if (top && has_def_prefix(self)) {
        parse_prefixed_def(self, name_idx, 0);
        return;
    }

    // `name: <T>...` はジェネリックの定義
    if (top && token->kind == TK_LAngleBracket) {
        parse_generic_def(self, name_idx);
        return;
    }

    // `name: asm { "..." }` インラインアセンブラ。`name`は変数にはならない
    if (token->kind == TK_Ident && strcmp(str_table_get(token->val_idx), "asm") == 0 &&
        peek_tkn(self) != NULL && peek_tkn(self)->kind == TK_LBrace) {
        if (top) {
            LOG_ERR("`asm`は関数の中でだけ使えます: %s", str_table_get(name_idx));
            exit(1);
        }
        parse_inline_asm(self, stmts);
        return;
    }
    // `name: {` はスコープ型
    if (token->kind == TK_LBrace) {
        parse_scope_ty(self, name_idx, stmts, top);
        return;
    }

    // `name: label` ラベルは関数の中だけで定義できる
    if (token->kind == TK_Ident && strcmp(str_table_get(token->val_idx), "label") == 0) {
        if (top) {
            LOG_ERR("ラベルは関数の中でだけ定義できます: %s", str_table_get(name_idx));
            exit(1);
        }
        append(stmts, make_label_node(self, name_idx));
        return;
    }

    // `label: jmp` `label: jmp.e expr`
    if (token->kind == TK_Ident && strcmp(str_table_get(token->val_idx), "jmp") == 0) {
        if (top) {
            LOG_ERR("`jmp`は関数の中でだけ使えます: %s", str_table_get(name_idx));
            exit(1);
        }
        append(stmts, make_jmp_node(self, name_idx));
        return;
    }

    const struct Tkn* after = peek_tkn(self);
    // `name: Struct::func()` 型は戻り値の型から推論する
    if (token->kind == TK_Ident && after != NULL && after->kind == TK_ColonColon) {
        const NodeIdx call = parse_expr(self);
        if (call == UINT32_MAX || self->nodes.kind[call] != CallExpr) {
            LOG_ERR("型を省略できるのは`Struct::func()`だけで初期化するときです: %s",
                str_table_get(name_idx));
            exit(1);
        }
        append_def(self, stmts, name_idx, (NodeIdx)push_nodes(&self->nodes, InferTy, 0, 0), call);
        return;
    }

    // トップレベルの引数だけ書いた関数
    if (top && token->kind == TK_LParen) {
        make_param_node(self, name_idx, (NodeIdx)push_nodes(&self->nodes, NullTy, 0, 0));
        return;
    }

    const NodeIdx ty_idx = parse_ty_node(self);
    token = current_tkn(self);
    TryNullExit(token);

    // トップレベルの戻り値の型がある関数
    if (top && (token->kind == TK_LParen || token->kind == TK_LBrace)) {
        make_param_node(self, name_idx, ty_idx);
        return;
    }

    // `name: 型 = 値` の`=`は省略できる。`{}`は構造体の値
    NodeIdx val_idx;
    if (!top && token->kind == TK_LBrace) {
        val_idx = parse_struct_lit(self, UINT32_MAX);
    } else {
        if (token->kind == TK_Equal) {
            advance_tkn(self);
        }
        val_idx = parse_expr(self);
    }
    // `name: ret value` の`name`が変数かブロックなら、そこに代入して抜ける
    if (!top && self->nodes.kind[ty_idx] == RetTy &&
        ret_to_name(self, stmts, name_idx, val_idx)) {
        return;
    }
    append_def(self, stmts, name_idx, ty_idx, val_idx);
}

void parse_item(struct Parser*restrict self, struct Scopes*restrict stmts, const int top, const NodeIdx block_param) {
    const int before = stmts->len;
    const struct Span first = diag_current();
    parse_item_body(self, stmts, top, block_param);
    const struct Span last = diag_last();
    for (int i = before; i < stmts->len; i++) {
        set_stmt_span(&self->nodes, stmts->idxs[i], first, last);
    }
}

// `{`から`}`までを読んで`stmts`に集める
void parse_block(struct Parser*restrict self, struct Scopes*restrict stmts, const int top, const NodeIdx block_param) {
    expect_tkn(self, TK_LBrace);
    for (;;) {
        const struct Tkn* token = current_tkn(self);
        TryNullExit(token);
        if (token->kind == TK_RBrace) {
            advance_tkn(self);
            return;
        }
        parse_item(self, stmts, top, block_param);
    }
}

// 型の本体は呼び出しごとに展開されるので、ラベルを書くと重複する
static void reject_labels(const struct Parser* self, const int before, const NodeIdx name_idx) {
    if ((int)self->label_id != before || pending_jmp_len() != 0) {
        LOG_ERR("型の定義にはラベルと`jmp`を書けません: %s", str_table_get(name_idx));
        exit(1);
    }
}

// `list`の中身を`self->scopes`に連続して置き、その範囲のScopeNodeを作る
int push_scope_node(struct Parser*restrict self, const struct Scopes*restrict list) {
    const int start = self->scopes.len;
    for (int i = 0; i < list->len; i++) {
        if (push_scopes(&self->scopes, list->idxs[i]) < 0) {
            exit(1);
        }
    }
    return push_nodes(&self->nodes, ScopeNode, (NodeIdx)start, (NodeIdx)list->len);
}

// 修飾を外して型の本体のScopeNodeを返す
// ブロックを受け取る修飾があれば`takes_block`を1にする
static NodeIdx ty_body(const struct Nodes*restrict n, NodeIdx idx, int*restrict takes_block) {
    *takes_block = 0;
    while (n->kind[idx] == ModifierTy) {
        *takes_block |= n->right[idx] == UINT32_MAX;
        idx = n->left[idx];
    }
    return idx;
}

// 引数を持つ型は DefAllVar(DefVar(name, ScopeNode), 引数) として記録されている
// ScopeNodeは ModifierTy で包まれることがある
// 後から定義したものを優先し、なければ -1
static int find_param_ty(const struct Parser*restrict self, const char*restrict name) {
    const struct Nodes* n = &self->nodes;
    for (int i = n->node_len - 1; i >= 0; i--) {
        if (n->kind[i] != DefAllVar) {
            continue;
        }
        const NodeIdx def = n->left[i];
        int takes_block;
        if (n->kind[ty_body(n, n->right[def], &takes_block)] == ScopeNode &&
            strcmp(str_table_get(n->left[def]), name) == 0) {
            return i;
        }
    }
    return -1;
}

// 引数の木を左から順に`out`へ並べる
static void collect_params(const struct Nodes*restrict n, const NodeIdx idx, struct Scopes*restrict out) {
    if (n->kind[idx] == ParamBranch) {
        collect_params(n, n->left[idx], out);
        collect_params(n, n->right[idx], out);
    } else if (n->kind[idx] == Param) {
        if (push_scopes(out, idx) < 0) {
            exit(1);
        }
    }
}

// 関数の一番外側の階層を作り、引数を変数として登録する
static void enter_func(struct Parser* self, const NodeIdx param_idx) {
    struct Scopes params;
    if (init_scopes(&params) == -1) {
        exit(1);
    }
    collect_params(&self->nodes, param_idx, &params);
    ret_scope_enter(UINT32_MAX, 1);
    for (int i = 0; i < params.len; i++) {
        ret_scope_declare(self->nodes.left[params.idxs[i]]);
    }
    del_scopes(&params);
}

// `(expr:expr)*`を持つ本体を型として記録する
static void define_ty(struct Parser*restrict self, const NodeIdx name_idx, const struct Scopes*restrict body, const NodeIdx param_idx) {
    const int scope_node = push_scope_node(self, body);
    const int def_idx = push_nodes(&self->nodes, DefVar, name_idx, (NodeIdx)scope_node);
    push_nodes(&self->nodes, DefAllVar, def_idx, param_idx);
}

// 型の引数は型名だけ
static void check_ty_params(const struct Parser* self, const NodeIdx name_idx, const NodeIdx param_idx) {
    struct Scopes params;
    if (init_scopes(&params) == -1) {
        exit(1);
    }
    collect_params(&self->nodes, param_idx, &params);
    for (int i = 0; i < params.len; i++) {
        if (self->nodes.kind[self->nodes.right[params.idxs[i]]] != TyName) {
            LOG_ERR("型の引数には型名だけが使えます: %s", str_table_get(name_idx));
            exit(1);
        }
    }
    del_scopes(&params);
}

void define_block_ty(struct Parser* self, const NodeIdx name_idx,
    const NodeIdx param_idx, const NodeIdx modifiers) {
    struct Scopes stmts;
    if (init_scopes(&stmts) == -1) {
        exit(1);
    }
    NodeIdx block_param = UINT32_MAX;
    for (NodeIdx modifier = modifiers; self->nodes.kind[modifier] == ModifierTy;
        modifier = self->nodes.left[modifier]) {
        if (self->nodes.right[modifier] == UINT32_MAX) {
            const NodeIdx inner = self->nodes.left[modifier];
            if (self->nodes.kind[inner] == ModifierTy &&
                self->nodes.right[inner] != UINT32_MAX) {
                block_param = self->nodes.right[inner];
            }
            break;
        }
    }
    const int labels = (int)self->label_id;
    clear_jmps();
    enter_func(self, param_idx);
    parse_block(self, &stmts, 0, block_param);
    ret_scope_leave(self, &stmts, 0);
    reject_labels(self, labels, name_idx);
    if (has_hole(self, &stmts)) {
        LOG_ERR("`{(expr:expr)*}`の修飾がある型の本体には`(expr:expr)*`を書けません: %s",
            str_table_get(name_idx));
        exit(1);
    }
    check_ty_params(self, name_idx, param_idx);

    NodeIdx inner = modifiers;
    while (self->nodes.kind[self->nodes.left[inner]] == ModifierTy) {
        inner = self->nodes.left[inner];
    }
    self->nodes.left[inner] = (NodeIdx)push_scope_node(self, &stmts);
    del_scopes(&stmts);

    const int def_idx = push_nodes(&self->nodes, DefVar, name_idx, modifiers);
    push_nodes(&self->nodes, DefAllVar, def_idx, param_idx);
}

// `name: {...}`
// `(expr:expr)*`があれば`name`を型として定義する
// なければ中身はその場にinline展開する。`parent`がNULLならトップレベルの直下
void parse_scope_ty(struct Parser*restrict self, const NodeIdx name_idx, struct Scopes*restrict parent, const int top) {
    struct Scopes body;
    if (init_scopes(&body) == -1) {
        exit(1);
    }
    const uint32_t funcs_len = self->func_nodes.node_len;
    const int labels = (int)self->label_id;
    const int jmp_count = pending_jmp_len();
    ret_scope_enter(name_idx, 0);
    parse_block(self, &body, top, UINT32_MAX);
    const int is_ty = has_hole(self, &body);
    // 型の本体は呼び出し位置に展開するので、定義した場所の名前は指せない
    if (ret_scope_leave(self, &body, 0) && is_ty) {
        LOG_ERR("型の定義の中の`ret`は、外の名前を指せません: %s", str_table_get(name_idx));
        exit(1);
    }

    if (is_ty) {
        if (self->func_nodes.node_len != funcs_len) {
            LOG_ERR("`(expr:expr)*`を持つ型の中には関数を書けません: %s", str_table_get(name_idx));
            exit(1);
        }
        if ((int)self->label_id != labels || pending_jmp_len() != jmp_count) {
            LOG_ERR("型の定義にはラベルと`jmp`を書けません: %s", str_table_get(name_idx));
            exit(1);
        }
        define_ty(self, name_idx, &body, (NodeIdx)push_nodes(&self->nodes, NullParam, 0, 0));
    } else if (parent != NULL) {
        const NodeIdx label = make_scope_label_candidate(self, name_idx);
        if (push_scopes(&body, label) < 0) {
            exit(1);
        }
        memmove(body.idxs + 1, body.idxs,
            sizeof(*body.idxs) * (size_t)(body.len - 1));
        body.idxs[0] = label;
        for (int i = 0; i < body.len; i++) {
            append(parent, body.idxs[i]);
        }
    } else if (body.len > 0) {
        LOG_ERR("トップレベルには値の定義を展開できません: %s", str_table_get(name_idx));
        exit(1);
    }
    del_scopes(&body);
}

// `name(args) {block}` (current_tknは`(`)
// 型の本体の`(expr:expr)*`をblockに置き換えて、
// 文として ParamBranch(引数の定義のScopeNode, 展開後のScopeNode) を追加する
static void parse_call(struct Parser*restrict self, const NodeIdx name_idx, struct Scopes*restrict stmts) {
    const char* name = str_table_get(name_idx);
    const int ty = find_param_ty(self, name);
    if (ty < 0) {
        LOG_ERR("呼び出せる型がありません(呼び出しより前に定義してください): %s", name);
        exit(1);
    }
    int takes_block;
    const NodeIdx body = ty_body(&self->nodes, self->nodes.right[self->nodes.left[ty]], &takes_block);

    struct Scopes params, args, block, expanded;
    if (init_scopes(&params) == -1 || init_scopes(&args) == -1 ||
        init_scopes(&block) == -1 || init_scopes(&expanded) == -1) {
        exit(1);
    }
    collect_params(&self->nodes, self->nodes.right[ty], &params);

    expect_tkn(self, TK_LParen);
    for (int i = 0; i < params.len; i++) {
        if (i > 0) {
            expect_tkn(self, TK_Comma);
        }
        const NodeIdx val_idx = parse_expr(self);
        if (val_idx == UINT32_MAX) {
            exit(1);
        }
        const NodeIdx param = params.idxs[i];
        const int def_idx = push_nodes(
            &self->nodes, DefVar, self->nodes.left[param], self->nodes.right[param]);
        append(&args, (NodeIdx)push_nodes(&self->nodes, DefAllVar, def_idx, val_idx));
    }
    // 引数が多い場合はここでエラーになる
    expect_tkn(self, TK_RParen);

    ret_scope_enter(UINT32_MAX, 0);
    for (int i = 0; i < params.len; i++) {
        ret_scope_declare(self->nodes.left[params.idxs[i]]);
    }
    parse_block(self, &block, 0, UINT32_MAX);
    if (has_hole(self, &block)) {
        LOG_ERR("呼び出しの`{}`には`(expr:expr)*`を書けません: %s", name);
        exit(1);
    }

    int has_block_slot = 0;
    for (NodeIdx i = 0; i < self->nodes.right[body]; i++) {
        const NodeIdx stmt = self->scopes.idxs[self->nodes.left[body] + i];
        if (self->nodes.kind[stmt] != NullParam && self->nodes.kind[stmt] != BlockParam) {
            append(&expanded, stmt);
            continue;
        }
        has_block_slot |= self->nodes.kind[stmt] == BlockParam;
        for (int j = 0; j < block.len; j++) {
            append(&expanded, block.idxs[j]);
        }
    }

    // 修飾で受け取るブロックは本体の後に実行する
    if (takes_block && !has_block_slot) {
        for (int i = 0; i < block.len; i++) {
            append(&expanded, block.idxs[i]);
        }
    }

    const int args_node = push_scope_node(self, &args);
    const int expanded_node = push_scope_node(self, &expanded);
    append(stmts, (NodeIdx)push_nodes(&self->nodes, ParamBranch, args_node, expanded_node));
    ret_scope_leave(self, stmts, stmts->len);
    // 型の本体で定義した変数も呼び出しの後で見える
    for (int i = 0; i < expanded.len; i++) {
        const NodeIdx stmt = expanded.idxs[i];
        if (self->nodes.kind[stmt] == DefAllVar) {
            const NodeIdx def = self->nodes.left[stmt];
            if (self->nodes.kind[self->nodes.right[def]] != RetTy) {
                ret_scope_declare(self->nodes.left[def]);
            }
        }
    }
    del_scopes(&params);
    del_scopes(&args);
    del_scopes(&block);
    del_scopes(&expanded);
}

// `name: (params) {...}` の本体
// `(expr:expr)*`があれば`name`を引数を持つ型として定義して -1、なければ関数本体のScopeNodeを返す
int parse_param_body(struct Parser* self, const NodeIdx name_idx, const NodeIdx param_idx) {
    struct Scopes stmts;
    if (init_scopes(&stmts) == -1) {
        exit(1);
    }
    const int labels = (int)self->label_id;
    self->label_len = 0;
    clear_jmps();
    enter_func(self, param_idx);
    parse_block(self, &stmts, 0, UINT32_MAX);
    ret_scope_leave(self, &stmts, 0);
    if (!has_hole(self, &stmts)) {
        resolve_jmps(self, &stmts);
    }
    self->label_len = 0;

    int body = -1;
    if (has_hole(self, &stmts)) {
        reject_labels(self, labels, name_idx);
        check_ty_params(self, name_idx, param_idx);
        define_ty(self, name_idx, &stmts, param_idx);
    } else {
        body = push_scope_node(self, &stmts);
    }
    del_scopes(&stmts);
    return body;
}

// 戻り値の型がある関数の本体
int parse_scope_expr(struct Parser* self, const NodeIdx param_idx) {
    const struct Tkn* token = current_tkn(self);
    if (token == NULL || token->kind != TK_LBrace) {
        LOG_ERR("{がない");
        return PE_NotFoundLBraceScopeStart;
    }

    // 中で型を定義しても文の範囲が連続するように、一旦ここに集める
    struct Scopes stmts;
    if (init_scopes(&stmts) == -1) {
        exit(1);
    }
    // ラベルはこの関数の中だけで有効
    self->label_len = 0;
    clear_jmps();
    enter_func(self, param_idx);
    parse_block(self, &stmts, 0, UINT32_MAX);
    ret_scope_leave(self, &stmts, 0);
    resolve_jmps(self, &stmts);
    self->label_len = 0;
    if (has_hole(self, &stmts)) {
        LOG_ERR("戻り値の型がある関数には`(expr:expr)*`を書けません");
        exit(1);
    }

    const int scope_node = push_scope_node(self, &stmts);
    del_scopes(&stmts);
    return scope_node;
}