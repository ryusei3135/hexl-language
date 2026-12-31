#include "expr.h"


// parse.c
int push_label_idx(struct Parser* self, const NodeIdx label_str_idx);

// 今の関数のラベルのidを返す。なければ -1
int get_label_id(const struct Parser* self, const NodeIdx name_idx) {
    const char* name = str_table_get(name_idx);
    for (int i = 0; i < (int)self->label_len; i++) {
        if (strcmp(str_table_get(self->label_str_idx[i]), name) == 0) {
            // 表には今の関数のラベルだけが順に並んでいるので、位置からidが決まる
            return (int)self->label_id - (int)self->label_len + i;
        }
    }
    return -1;
}

NodeIdx add_label(struct Parser* self, const NodeIdx def_name_idx);

// ラベルのノードを生成するjmpに使える
NodeIdx make_label_node(struct Parser* self, const NodeIdx def_name_idx) {
    advance_tkn(self);
    return add_label(self, def_name_idx);
}

NodeIdx make_scope_label_candidate(struct Parser* self, const NodeIdx name_idx) {
    return (NodeIdx)push_nodes(&self->nodes, ScopeLabel, name_idx, UINT32_MAX);
}

// トークンを進めずにラベルを登録してノードを作る
NodeIdx add_label(struct Parser* self, const NodeIdx def_name_idx) {
    if (get_label_id(self, def_name_idx) >= 0) {
        LOG_ERR("ラベルが重複しています: %s", str_table_get(def_name_idx));
        exit(1);
    }
    if (push_label_idx(self, def_name_idx) == ErrMemAllocFailed) {
        LOG_ERR("ラベルの追加に失敗しました");
        exit(1);
    }
    const NodeIdx ty_idx = push_nodes(&self->nodes, LabelTy, UINT32_MAX, UINT32_MAX);
    return push_nodes(&self->nodes, Label, ty_idx, self->label_id++);
}

// 後ろにあるラベルにも飛べるように、`jmp`は関数の最後まで読んでから解決する
struct PendingJmp {
    NodeIdx node;
    NodeIdx name;
};
static struct PendingJmp* jmps = NULL;
static int jmps_len = 0;
static int jmps_cap = 0;

int pending_jmp_len(void) {
    return jmps_len;
}

void clear_jmps(void) {
    jmps_len = 0;
}

static void find_scope_label_in_node(const struct Parser* self, const NodeIdx node,
    const NodeIdx name, NodeIdx* found, int* count);

static void find_scope_label_in_scope(const struct Parser* self, const NodeIdx scope_node,
    const NodeIdx name, NodeIdx* found, int* count) {
    if (scope_node >= (NodeIdx)self->nodes.node_len ||
        self->nodes.kind[scope_node] != ScopeNode) {
        return;
    }
    const NodeIdx start = self->nodes.left[scope_node];
    const NodeIdx len = self->nodes.right[scope_node];
    if (start > (NodeIdx)self->scopes.len || len > (NodeIdx)self->scopes.len - start) {
        return;
    }
    for (NodeIdx i = start; i < start + len; i++) {
        find_scope_label_in_node(self, self->scopes.idxs[i], name, found, count);
    }
}

static void find_scope_label_in_node(const struct Parser* self, const NodeIdx node,
    const NodeIdx name, NodeIdx* found, int* count) {
    if (node >= (NodeIdx)self->nodes.node_len) {
        return;
    }
    switch (self->nodes.kind[node]) {
        case ScopeLabel:
            if (strcmp(str_table_get(self->nodes.left[node]), str_table_get(name)) == 0) {
                *found = node;
                (*count)++;
            }
            break;
        case ScopeNode:
            find_scope_label_in_scope(self, node, name, found, count);
            break;
        case ParamBranch:
            find_scope_label_in_scope(self, self->nodes.left[node], name, found, count);
            find_scope_label_in_scope(self, self->nodes.right[node], name, found, count);
            break;
        default:
            break;
    }
}

void resolve_jmps(struct Parser* self, const struct Scopes* stmts) {
    for (int i = 0; i < jmps_len; i++) {
        int id = get_label_id(self, jmps[i].name);
        NodeIdx candidate = UINT32_MAX;
        int candidates = 0;
        for (int j = 0; j < stmts->len; j++) {
            find_scope_label_in_node(self, stmts->idxs[j], jmps[i].name,
                &candidate, &candidates);
        }
        if (candidates > 1 || (candidates == 1 && id >= 0)) {
            LOG_ERR("jmp先のラベルまたはスコープ名が重複しています: %s",
                str_table_get(jmps[i].name));
            exit(1);
        }
        if (candidates == 1) {
            const NodeIdx label_ty =
                (NodeIdx)push_nodes(&self->nodes, LabelTy, UINT32_MAX, UINT32_MAX);
            self->nodes.kind[candidate] = Label;
            self->nodes.left[candidate] = label_ty;
            self->nodes.right[candidate] = self->label_id;
            if (push_label_idx(self, jmps[i].name) == ErrMemAllocFailed) {
                LOG_ERR("ラベルの追加に失敗しました");
                exit(1);
            }
            id = (int)self->label_id++;
        }
        if (id < 0) {
            LOG_ERR("この関数にラベルがありません: %s", str_table_get(jmps[i].name));
            exit(1);
        }
        self->nodes.right[jmps[i].node] = (NodeIdx)id;
    }
    jmps_len = 0;
}

// `jmp.`の後に書ける名前
static const struct {
    const char* name;
    enum JmpCc cc;
} jmp_conditions[] = {
    {"e", CC_E}, {"z", CC_E}, {"ne", CC_NE}, {"nz", CC_NE},
    {"a", CC_A}, {"nbe", CC_A}, {"ae", CC_AE}, {"nb", CC_AE},
    {"b", CC_B}, {"nae", CC_B}, {"be", CC_BE}, {"na", CC_BE},
    {"g", CC_G}, {"nle", CC_G}, {"ge", CC_GE}, {"nl", CC_GE},
    {"l", CC_L}, {"nge", CC_L}, {"le", CC_LE}, {"ng", CC_LE}, {"jng", CC_LE},
    {"s", CC_S}, {"ns", CC_NS}, {"o", CC_O}, {"no", CC_NO},
};

// `jmp.`の後の名前を読む
static enum JmpCc parse_jmp_cc(struct Parser* self) {
    const struct Tkn* t = current_tkn(self);
    TryNullExit(t);
    if (t->kind == TK_Ident) {
        const char* name = str_table_get(t->val_idx);
        for (size_t i = 0; i < sizeof(jmp_conditions) / sizeof(jmp_conditions[0]); i++) {
            if (strcmp(name, jmp_conditions[i].name) == 0) {
                advance_tkn(self);
                return jmp_conditions[i].cc;
            }
        }
        LOG_ERR("`jmp.%s`はありません", name);
        exit(1);
    }
    LOG_ERR("`jmp.`の後には`e`や`ne`などの条件を書きます %s", TK_NAME[t->kind]);
    exit(1);
}

// `from`から今の位置までが、かっこを除くと連結の`expr`引数1つだけなら1
static int is_chain_arg_only(const struct Parser* self, const size_t from) {
    int found = 0;
    for (size_t i = from; i < self->idx; i++) {
        const struct Tkn* t = &self->tkns[i];
        if (t->kind == TK_LParen || t->kind == TK_RParen) {
            continue;
        }
        if (found || t->kind != TK_Ident || chain_arg((NodeIdx)t->val_idx) == UINT32_MAX) {
            return 0;
        }
        found = 1;
    }
    return found;
}

// `label: jmp` か `label: jmp.e expr` (current_tknは`jmp`)
// Jmpノードは left=条件のノード(無条件ならUINT32_MAX), right=ラベルのid
static NodeIdx push_jmp(struct Parser* self, const NodeIdx cond, const NodeIdx label_name_idx);

NodeIdx add_jmp(struct Parser* self, const NodeIdx label_name_idx) {
    return push_jmp(self, UINT32_MAX, label_name_idx);
}

NodeIdx make_jmp_node(struct Parser* self, const NodeIdx label_name_idx) {
    advance_tkn(self);
    NodeIdx cond = UINT32_MAX;
    if (self->idx < self->tkns_len && GET_TKN_KIND(self) == TK_ColonColon) {
        LOG_ERR("`jmp::cond(..)`は廃止しました。`jmp.ne 式`や`jmp.l a < b`の形で書いてください");
        exit(1);
    }
    if (self->idx < self->tkns_len && GET_TKN_KIND(self) == TK_Dot) {
        advance_tkn(self);
        uint32_t cc = parse_jmp_cc(self);
        const size_t from = self->idx;
        const NodeIdx expr = parse_expr(self);
        if (expr == UINT32_MAX) {
            exit(1);
        }
        if (is_chain_arg_only(self, from)) {
            cc |= JMP_AS_VALUE;
        }
        cond = (NodeIdx)push_nodes(&self->nodes, JmpCond, expr, cc);
    }
    return push_jmp(self, cond, label_name_idx);
}

static NodeIdx push_jmp(struct Parser* self, const NodeIdx cond, const NodeIdx label_name_idx) {
    const NodeIdx node = (NodeIdx)push_nodes(&self->nodes, Jmp, cond, UINT32_MAX);

    if (jmps_len >= jmps_cap) {
        const int new_cap = jmps_cap + INIT_MALLOC_MEM_LEN;
        struct PendingJmp* tmp = realloc(jmps, sizeof(*tmp) * (size_t)new_cap);
        if (tmp == NULL) {
            LOG_ERR("jmpの追加に失敗しました");
            exit(1);
        }
        jmps = tmp;
        jmps_cap = new_cap;
    }
    jmps[jmps_len++] = (struct PendingJmp){node, label_name_idx};
    return node;
}

// 未解決の`jmp`のリストを解放する
void jmp_list_del(void) {
    free(jmps);
    jmps = NULL;
    jmps_len = 0;
    jmps_cap = 0;
}
