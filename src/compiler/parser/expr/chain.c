/*
*  `S::if(..) {..}: elif(..) {..}: else {..}` のように連結して呼ぶメンバーの処理
*  定義ではトークンの位置だけを覚え、呼び出しのたびに本体を読み直して展開する
*/

#include "parse.h"
#include "expr.h"


#define MAX_CHAIN_PARAMS 6

#define FAIL(...) do { LOG_ERR(__VA_ARGS__); exit(1); } while (0)

struct ChainMember {
    NodeIdx owner;
    NodeIdx name;
    NodeIdx params[MAX_CHAIN_PARAMS];
    int params_len;
    // `:block {(expr:expr)*}` の名前。なければ UINT32_MAX
    NodeIdx block_name;
    // 呼び出しに`{}`が必要か
    int takes_block;
    // 型が`S::end`だけか、型を省略したら1。連結はここで終わる
    int is_end;
    // 本体の`{`の位置
    size_t body;
};

static struct ChainMember* members = NULL;
static int members_len = 0;

// `end: {}` を持つ構造体の名前
static NodeIdx* end_owners = NULL;
static int end_owners_len = 0;

// 展開中のメンバー
struct Expansion {
    const struct ChainMember* member;
    const NodeIdx* args;
    int serial;
    int chain_serial;
};
static const struct Expansion* expansion = NULL;
static int serial_count = 0;


static int same(const NodeIdx a, const NodeIdx b) {
    return strcmp(str_table_get(a), str_table_get(b)) == 0;
}

static int is_word(const struct Tkn*restrict t, const char*restrict word) {
    return t != NULL && t->kind == TK_Ident && strcmp(str_table_get(t->val_idx), word) == 0;
}

static const struct Tkn* tkn_at(const struct Parser* self, const size_t offset) {
    return self->idx + offset < self->tkns_len ? &self->tkns[self->idx + offset] : NULL;
}

static int kind_at(const struct Parser* self, const size_t offset, const enum TknKind kind) {
    const struct Tkn* t = tkn_at(self, offset);
    return t != NULL && t->kind == kind;
}

static void expect(struct Parser* self, const enum TknKind kind) {
    const struct Tkn* t = current_tkn(self);
    TryNullExit(t);
    if (t->kind != kind) {
        FAIL("%s がありません -> %s", TK_NAME[kind], TK_NAME[t->kind]);
    }
    advance_tkn(self);
}

static NodeIdx expect_name(struct Parser* self) {
    const struct Tkn* t = current_tkn(self);
    TryNullExit(t);
    if (t->kind != TK_Ident) {
        FAIL("名前が必要です %s", TK_NAME[t->kind]);
    }
    advance_tkn(self);
    return (NodeIdx)t->val_idx;
}

static void expect_word(struct Parser*restrict self, const char*restrict word) {
    const NodeIdx name = expect_name(self);
    if (strcmp(str_table_get(name), word) != 0) {
        FAIL("`%s`が必要です: %s", word, str_table_get(name));
    }
}

static int has_end_label(const NodeIdx owner) {
    for (int i = 0; i < end_owners_len; i++) {
        if (same(end_owners[i], owner)) {
            return 1;
        }
    }
    return 0;
}

static const struct ChainMember* find_member(const NodeIdx name, const NodeIdx* owner) {
    const struct ChainMember* found = NULL;
    for (int i = 0; i < members_len; i++) {
        if (!same(members[i].name, name) || (owner != NULL && !same(members[i].owner, *owner))) {
            continue;
        }
        if (found != NULL) {
            FAIL("同じ名前のメンバーが複数の型にあります: %s", str_table_get(name));
        }
        found = &members[i];
    }
    return found;
}

// current_tknから`S::name(`が始まっていて、`S`の`name`が連結できるメンバーなら1
// 普通の構造体と同じで、最初の呼び出しには構造体の名前が必要
int is_chain_call(const struct Parser* self) {
    if (!kind_at(self, 0, TK_Ident) || !kind_at(self, 1, TK_ColonColon) ||
        !kind_at(self, 2, TK_Ident) || !kind_at(self, 3, TK_LParen)) {
        return 0;
    }
    const NodeIdx owner = (NodeIdx)tkn_at(self, 0)->val_idx;
    const NodeIdx name = (NodeIdx)tkn_at(self, 2)->val_idx;
    return find_member(name, &owner) != NULL;
}

// 本体の`{`から対応する`}`の後ろまで進める
static void skip_body(struct Parser* self) {
    int depth = 0;
    do {
        const struct Tkn* t = current_tkn(self);
        TryNullExit(t);
        depth += t->kind == TK_LBrace ? 1 : t->kind == TK_RBrace ? -1 : 0;
        advance_tkn(self);
    } while (depth > 0);
}

// structの中の`name:`の後ろ。連結のメンバーか`end: {}`なら読んで1を返す
int parse_chain_member(struct Parser* self, const NodeIdx owner, const NodeIdx name) {
    const int end_scope = kind_at(self, 0, TK_LBrace) && kind_at(self, 1, TK_RBrace);
    if (is_word(tkn_at(self, 0), "label") || end_scope) {
        if (strcmp(str_table_get(name), "end") != 0) {
            FAIL("structの中に書けるラベルスコープは`end`だけです: %s", str_table_get(name));
        }
        NodeIdx* tmp = realloc(end_owners, sizeof(*tmp) * (size_t)(end_owners_len + 1));
        if (tmp == NULL) {
            FAIL("メモリの確保に失敗しました");
        }
        end_owners = tmp;
        end_owners[end_owners_len++] = owner;
        advance_tkn(self);
        if (end_scope) {
            expect(self, TK_RBrace);
        }
        return 1;
    }

    // `inline:(..)` `pub:inline:(..)` `inline:S::end` `pub:inline:S::end`。`inline:int`は普通のメソッド
    // 連結のメンバーは呼び出し位置に展開するだけなので、`pub`は読み飛ばす
    const size_t pub_len = is_word(tkn_at(self, 0), "pub") && kind_at(self, 1, TK_Colon) ? 2 : 0;
    if (!is_word(tkn_at(self, pub_len), "inline") || !kind_at(self, pub_len + 1, TK_Colon)) {
        return 0;
    }
    const size_t head = pub_len + 2;
    if (!(kind_at(self, head, TK_LParen) || kind_at(self, head + 1, TK_ColonColon))) {
        return 0;
    }
    self->idx += head;

    struct ChainMember m = {.owner = owner, .name = name, .block_name = UINT32_MAX};
    if (kind_at(self, 0, TK_LParen)) {
        advance_tkn(self);
        while (!kind_at(self, 0, TK_RParen)) {
            if (m.params_len > 0) {
                expect(self, TK_Comma);
            }
            if (m.params_len >= MAX_CHAIN_PARAMS) {
                FAIL("引数は%d個までです", MAX_CHAIN_PARAMS);
            }
            m.params[m.params_len++] = expect_name(self);
            expect(self, TK_Colon);
            expect_word(self, "expr");
        }
        advance_tkn(self);

        // `: block {(expr:expr)*}`
        if (kind_at(self, 0, TK_Colon) && kind_at(self, 2, TK_LBrace)) {
            advance_tkn(self);
            m.block_name = expect_name(self);
            m.takes_block = 1;
            expect(self, TK_LBrace);
            expect(self, TK_LParen);
            expect_word(self, "expr");
            expect(self, TK_Colon);
            expect_word(self, "expr");
            expect(self, TK_RParen);
            expect(self, TK_Asterisk);
            expect(self, TK_RBrace);
        }
        // `: S|S::end`。型を省略したメンバーは、後ろに何もつなげない
        if (kind_at(self, 0, TK_Colon)) {
            advance_tkn(self);
            if (!same(expect_name(self), owner)) {
                FAIL("連結の型にはこのstructを書きます: %s", str_table_get(owner));
            }
            expect(self, TK_Pipe);
            if (!same(expect_name(self), owner)) {
                FAIL("連結の型は`S|S::end`の形で書きます");
            }
            expect(self, TK_ColonColon);
            expect_word(self, "end");
        } else {
            m.is_end = 1;
        }
    } else {
        if (!same(expect_name(self), owner)) {
            FAIL("終端の型は`%s::end`と書きます", str_table_get(owner));
        }
        expect(self, TK_ColonColon);
        expect_word(self, "end");
        m.is_end = 1;
    }

    if (!kind_at(self, 0, TK_LBrace)) {
        FAIL("メンバーの本体がありません: %s", str_table_get(name));
    }
    m.body = self->idx;
    // 本体の`(expr:expr)*`もブロックを受け取る
    size_t end = self->idx;
    skip_body(self);
    for (; end + 3 < self->idx; end++) {
        if (self->tkns[end].kind == TK_LParen && is_word(&self->tkns[end + 1], "expr") &&
            self->tkns[end + 2].kind == TK_Colon) {
            m.takes_block = 1;
        }
    }

    struct ChainMember* tmp = realloc(members, sizeof(*tmp) * (size_t)(members_len + 1));
    if (tmp == NULL) {
        FAIL("メモリの確保に失敗しました");
    }
    members = tmp;
    members[members_len++] = m;
    return 1;
}

// 展開ごとに別のラベルになる名前を作る。`#`はソースに書けないので重ならない
static NodeIdx local_name(const char* name, const int serial) {
    char mangled[256];
    const int len = snprintf(mangled, sizeof(mangled), "%s#%d", name, serial);
    const int idx = len < 0 || len >= (int)sizeof(mangled) ? -1 : push_str_table(mangled, (uint32_t)len);
    if (idx < 0) {
        FAIL("ラベルの名前を作れません: %s", name);
    }
    return (NodeIdx)idx;
}

static NodeIdx end_name(const NodeIdx owner, const int chain_serial) {
    char name[256];
    snprintf(name, sizeof(name), "%s::end", str_table_get(owner));
    return local_name(name, chain_serial);
}

// 展開中の本体で、引数の名前なら呼び出し元の式を返す。違えば UINT32_MAX
NodeIdx chain_arg(const NodeIdx name) {
    if (expansion != NULL) {
        for (int i = 0; i < expansion->member->params_len; i++) {
            if (same(expansion->member->params[i], name)) {
                return expansion->args[i];
            }
        }
    }
    return UINT32_MAX;
}

static void append_node(struct Scopes* list, const NodeIdx node) {
    if (push_scopes(list, node) < 0) {
        exit(1);
    }
}

static void append_block(struct Scopes*restrict out, const struct Scopes*restrict block) {
    for (int i = 0; i < block->len; i++) {
        append_node(out, block->idxs[i]);
    }
}

// 本体を呼び出し位置に展開する
static void expand(struct Parser*restrict self, const struct ChainMember*restrict m, const NodeIdx*restrict args,
    const struct Scopes*restrict block, const int chain_serial, struct Scopes*restrict out) {
    const size_t caller = self->idx;
    const struct Expansion e = {m, args, serial_count++, chain_serial};
    expansion = &e;
    self->idx = m->body;
    expect(self, TK_LBrace);
    while (!kind_at(self, 0, TK_RBrace)) {
        const struct Tkn* t = current_tkn(self);
        TryNullExit(t);
        // `(expr:expr)*`
        if (t->kind == TK_LParen) {
            expect(self, TK_LParen);
            expect_word(self, "expr");
            expect(self, TK_Colon);
            expect_word(self, "expr");
            expect(self, TK_RParen);
            expect(self, TK_Asterisk);
            append_block(out, block);
            continue;
        }
        // `block()`
        if (t->kind == TK_Ident && m->block_name != UINT32_MAX &&
            same((NodeIdx)t->val_idx, m->block_name) && kind_at(self, 1, TK_LParen)) {
            advance_tkn(self);
            expect(self, TK_LParen);
            expect(self, TK_RParen);
            append_block(out, block);
            continue;
        }
        // `S::end: jmp` 連結の終わりへ飛ぶ
        if (t->kind == TK_Ident && same((NodeIdx)t->val_idx, m->owner) &&
            kind_at(self, 1, TK_ColonColon) && is_word(tkn_at(self, 2), "end") &&
            kind_at(self, 3, TK_Colon) && is_word(tkn_at(self, 4), "jmp")) {
            if (!has_end_label(m->owner)) {
                FAIL("`end: {}`がありません: %s", str_table_get(m->owner));
            }
            self->idx += 4;
            append_node(out, make_jmp_node(self, end_name(m->owner, chain_serial)));
            continue;
        }
        // ラベルとjmpの名前は展開ごとの名前にする
        if (t->kind == TK_Ident && kind_at(self, 1, TK_Colon) &&
            (is_word(tkn_at(self, 2), "label") || is_word(tkn_at(self, 2), "jmp") ||
             (kind_at(self, 2, TK_LBrace) && kind_at(self, 3, TK_RBrace)))) {
            const NodeIdx name = local_name(str_table_get((NodeIdx)t->val_idx), e.serial);
            const int is_label = is_word(tkn_at(self, 2), "label");
            self->idx += 2;
            if (is_label) {
                append_node(out, make_label_node(self, name));
            } else if (is_word(current_tkn(self), "jmp")) {
                append_node(out, make_jmp_node(self, name));
            } else {
                expect(self, TK_LBrace);
                expect(self, TK_RBrace);
                append_node(out, make_scope_label_candidate(self, name));
            }
            continue;
        }
        parse_item(self, out, 0, UINT32_MAX);
    }
    expansion = NULL;
    self->idx = caller;
}

// `S::if(..) {..}: elif(..) {..}: else {..}` (current_tknは構造体の名前`S`)
// 2つ目以降は同じ構造体のメンバーなので`S::`を付けない
void parse_chain(struct Parser*restrict self, struct Scopes*restrict out, const NodeIdx value_name) {
    const int chain_serial = serial_count++;
    const NodeIdx owner = expect_name(self);
    expect(self, TK_ColonColon);
    const struct ChainMember* m = find_member(expect_name(self), &owner);
    // 連結の全体で1つの階層。`val: S::if..`の`val`はこの階層の名前
    const int start = out->len;
    ret_scope_enter(value_name, 0);

    for (;;) {
        NodeIdx args[MAX_CHAIN_PARAMS];
        if (m->params_len > 0 || kind_at(self, 0, TK_LParen)) {
            expect(self, TK_LParen);
            for (int i = 0; i < m->params_len; i++) {
                if (i > 0) {
                    expect(self, TK_Comma);
                }
                args[i] = parse_expr(self);
                if (args[i] == UINT32_MAX) {
                    exit(1);
                }
            }
            expect(self, TK_RParen);
        }

        struct Scopes block;
        if (init_scopes(&block) == -1) {
            exit(1);
        }
        if (m->takes_block) {
            ret_scope_enter(UINT32_MAX, 0);
            parse_block(self, &block, 0, UINT32_MAX);
            ret_scope_leave(self, &block, 0);
        }
        // 展開はメンバーの表を増やさないので、`m`はそのまま使える
        const int is_end = m->is_end;
        expand(self, m, args, &block, chain_serial, out);
        del_scopes(&block);

        if (is_end) {
            break;
        }
        // `S|S::end`で次のメンバーを呼ばなければ、`S::end`としてここで終える
        // 後ろの`S::end: {}`の展開はループの外で行う
        if (!kind_at(self, 0, TK_Colon)) {
            break;
        }
        advance_tkn(self);
        const NodeIdx next = expect_name(self);
        m = find_member(next, &owner);
        if (m == NULL) {
            FAIL("`%s`にないメンバーはつなげられません: %s",
                str_table_get(owner), str_table_get(next));
        }
    }
    if (kind_at(self, 0, TK_Colon)) {
        FAIL("`%s::end`の後ろには何もつなげられません", str_table_get(owner));
    }
    if (has_end_label(owner)) {
        append_node(out, add_label(self, end_name(owner, chain_serial)));
    }
    ret_scope_leave(self, out, start);
}

// 連結呼び出しの定義の情報を解放する
void chain_del(void) {
    free(members);
    members = NULL;
    members_len = 0;
    free(end_owners);
    end_owners = NULL;
    end_owners_len = 0;
}
