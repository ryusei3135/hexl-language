/*
*  `name: ret value` の `name` を探すための `{}` の階層の管理
*
*  `name` が変数か、囲んでいるブロック `name: {}` なら、関数から戻る代わりに
*  値を代入して、`name` がある階層まで抜ける。`{}`はパーサーで展開されて
*  残らないので、抜ける先は `jmp` とラベルにする
*/

#include "parse.h"
#include "expr.h"


struct RetScope {
    // この階層で定義した変数の名前
    struct Scopes vars;
    // `name: {}` の名前。違えば UINT32_MAX。名前は一つ外の階層にある
    NodeIdx block_name;
    // この階層の直後に置くラベル。抜けてくる`ret`がなければ UINT32_MAX
    NodeIdx end_label;
    // 関数の一番外側なら1。これより外は探さない
    int is_func;
    // `block_name`を変数として定義する必要があるか
    int needs_var;
    // この階層より外の名前を`ret`が指したか
    int escaped;
};

static struct RetScope* levels = NULL;
static int levels_len = 0;
static int levels_cap = 0;
static int label_count = 0;


static NodeIdx intern(const char* str) {
    const int idx = push_str_table(str, (uint32_t)strlen(str));
    if (idx < 0) {
        LOG_ERR("メモリの確保に失敗しました");
        exit(1);
    }
    return (NodeIdx)idx;
}

static int declared_in(const struct RetScope* level, const NodeIdx name) {
    for (int i = 0; i < level->vars.len; i++) {
        if (strcmp(str_table_get(level->vars.idxs[i]), str_table_get(name)) == 0) {
            return 1;
        }
    }
    return 0;
}

void ret_scope_enter(const NodeIdx block_name, const int is_func) {
    if (levels_len >= levels_cap) {
        const int new_cap = levels_cap + INIT_MALLOC_MEM_LEN;
        struct RetScope* tmp = realloc(levels, sizeof(*tmp) * (size_t)new_cap);
        if (tmp == NULL) {
            LOG_ERR("メモリの確保に失敗しました");
            exit(1);
        }
        levels = tmp;
        levels_cap = new_cap;
    }
    struct RetScope* level = &levels[levels_len++];
    *level = (struct RetScope){
        .block_name = block_name, .end_label = UINT32_MAX, .is_func = is_func};
    if (init_scopes(&level->vars) == -1) {
        exit(1);
    }
}

void ret_scope_declare(const NodeIdx name) {
    if (levels_len > 0 && push_scopes(&levels[levels_len - 1].vars, name) < 0) {
        exit(1);
    }
}

// `name: mut:ret 0`。型は関数の戻り値の型になる
static NodeIdx make_block_var(struct Parser* self, const NodeIdx name) {
    const NodeIdx ret_ty = (NodeIdx)push_nodes(&self->nodes, RetTy, 0, 0);
    const NodeIdx mut_ty = (NodeIdx)push_nodes(&self->nodes, ModifierTy, ret_ty, intern("mut"));
    const NodeIdx def = (NodeIdx)push_nodes(&self->nodes, DefVar, name, mut_ty);
    const NodeIdx zero = (NodeIdx)push_nodes(&self->nodes, NumLiteral, intern("0"), UINT32_MAX);
    return (NodeIdx)push_nodes(&self->nodes, DefAllVar, def, zero);
}

// 階層を閉じる。`list`の`start`番目からがこの階層の文(直後に文を足せるリスト)
// 外の名前を指す`ret`が中にあれば1を返す
int ret_scope_leave(struct Parser*restrict self, struct Scopes*restrict list, const int start) {
    struct RetScope level = levels[--levels_len];

    if (level.needs_var) {
        // この階層の文の先頭に差し込む
        const NodeIdx def = make_block_var(self, level.block_name);
        if (push_scopes(list, def) < 0) {
            exit(1);
        }
        memmove(list->idxs + start + 1, list->idxs + start,
            sizeof(*list->idxs) * (size_t)(list->len - 1 - start));
        list->idxs[start] = def;
        ret_scope_declare(level.block_name);
    }
    if (level.end_label != UINT32_MAX &&
        push_scopes(list, add_label(self, level.end_label)) < 0) {
        exit(1);
    }
    // ブロックで定義した変数はブロックの後も見える
    if (!level.is_func) {
        for (int i = 0; i < level.vars.len; i++) {
            ret_scope_declare(level.vars.idxs[i]);
        }
    }
    del_scopes(&level.vars);
    return level.escaped;
}

// `name`がある階層。なければ -1。ブロックの名前なら`*is_block`を1にする
static int find_level(const NodeIdx name, int* is_block) {
    for (int i = levels_len - 1; i >= 0; i--) {
        *is_block = 0;
        if (declared_in(&levels[i], name)) {
            return i;
        }
        if (levels[i].is_func) {
            break;
        }
        if (i > 0 && levels[i].block_name != UINT32_MAX &&
            strcmp(str_table_get(levels[i].block_name), str_table_get(name)) == 0) {
            // 外の階層に同じ名前の変数があれば、新しく定義せずそれを使う
            *is_block = !declared_in(&levels[i - 1], name);
            return i - 1;
        }
    }
    return -1;
}

// `name: ret value` の`name`があれば、代入と抜ける`jmp`を`stmts`に足して1を返す
int ret_to_name(struct Parser*restrict self, struct Scopes*restrict stmts,
    const NodeIdx name, const NodeIdx value) {
    int is_block;
    const int target = find_level(name, &is_block);
    if (target < 0) {
        return 0;
    }
    if (value == UINT32_MAX ||
        push_scopes(stmts, (NodeIdx)push_nodes(&self->nodes, Assign, name, value)) < 0) {
        exit(1);
    }
    // すでに同じ階層なら抜ける必要はない
    if (target == levels_len - 1) {
        return 1;
    }
    for (int i = target + 1; i < levels_len; i++) {
        levels[i].escaped = 1;
    }
    // `name`の階層の一つ内側を抜けると、`name`の階層に戻る
    struct RetScope* child = &levels[target + 1];
    child->needs_var |= is_block;
    if (child->end_label == UINT32_MAX) {
        // `#`はソースに書けないので、書かれたラベルと重ならない
        char label[32];
        snprintf(label, sizeof(label), "ret#%d", label_count++);
        child->end_label = intern(label);
    }
    if (push_scopes(stmts, add_jmp(self, child->end_label)) < 0) {
        exit(1);
    }
    return 1;
}

// 階層のスタックを解放する。各階層の`vars`は`ret_scope_leave`で解放済み
void ret_scope_del(void) {
    free(levels);
    levels = NULL;
    levels_len = 0;
    levels_cap = 0;
}
