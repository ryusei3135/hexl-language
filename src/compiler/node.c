#include "node.h"
#include "common.h"
#include <limits.h>


// scope
int init_scopes(struct Scopes* self) {
    if (self == NULL) {
        return -1;
    }
    self->idxs = MALLOC_NODE_IDX;
    if (self->idxs == NULL) {
        return -1;
    }

    // ノードのメモリの情報の初期化
    self->cap = INIT_MALLOC_MEM_LEN;
    self->len = 0;
    return 0;
}

void del_scopes(struct Scopes* self) {
    if (self == NULL) {
        return;
    }
    free(self->idxs);
    memset(self, 0, sizeof(*self));
}

// ノードを追加する関数
int push_scopes(struct Scopes* n, const NodeIdx new_idx) {
    if (n == NULL || n->idxs == NULL) {
        return -1;
    }
    if (n->len == n->cap) {
        if (n->cap > INT_MAX - INIT_MALLOC_MEM_LEN) {
            return -1;
        }

        int new_cap = n->cap + INIT_MALLOC_MEM_LEN;
        REALLOC_NODE_IDX(idxs, n->idxs);
        if (idxs == NULL) {
            return -1;
        }

        n->idxs = idxs;
        n->cap = new_cap;
    }

    int idx = n->len;
    n->idxs[idx] = new_idx;
    n->len++;
    return idx;
}

NodeIdx scopes_get(const struct Scopes* self, int idx) {
    if (self == NULL || idx < 0 || idx >= self->len) {
        return UINT32_MAX;
    }
    return self->idxs[idx];
}

// nodes

int init_nodes(struct Nodes* self) {
    self->kind = (enum NodeKind*)malloc(sizeof(enum NodeKind) * INIT_MALLOC_MEM_LEN);
    self->left = MALLOC_NODE_IDX;
    self->right = MALLOC_NODE_IDX;
    self->span = (struct Span*)malloc(sizeof(struct Span) * INIT_MALLOC_MEM_LEN);
    self->is_stmt = (char*)malloc(INIT_MALLOC_MEM_LEN);

    if (self->kind == NULL || self->left == NULL || self->right == NULL ||
        self->span == NULL || self->is_stmt == NULL) {
        free(self->span);
        free(self->is_stmt);
        free(self->kind);
        free(self->left);
        free(self->right);
        return -1;
    }

    // ノードのメモリの情報の初期化
    self->node_cap = INIT_MALLOC_MEM_LEN;
    self->node_len = 0;
    return 0;
}

void del_nodes(struct Nodes* self) {
    free(self->kind);
    free(self->left);
    free(self->right);
    free(self->span);
    free(self->is_stmt);

    self->node_cap = 0;
    self->node_len = 0;
}

// ノードを追加する関数
int push_nodes(struct Nodes* n, const enum NodeKind k, NodeIdx l, NodeIdx r) {
    if (n->node_len == n->node_cap) {
        int new_cap = n->node_cap + INIT_MALLOC_MEM_LEN;
        enum NodeKind* kinds = (enum NodeKind*)realloc(
            n->kind, sizeof(enum NodeKind) * (size_t)new_cap);
        if (kinds == NULL) {
            return ErrMemAllocFailed;
        }
        REALLOC_NODE_IDX(left, n->left);
        if (left == NULL) {
            n->kind = kinds;
            return ErrMemAllocFailed;
        }
        REALLOC_NODE_IDX(right, n->right);
        if (right == NULL) {
            n->kind = kinds;
            n->left = left;
            return ErrMemAllocFailed;
        }

        n->kind = kinds;
        n->left = left;
        n->right = right;

        struct Span* span = (struct Span*)realloc(n->span, sizeof(struct Span) * (size_t)new_cap);
        if (span == NULL) {
            return ErrMemAllocFailed;
        }
        n->span = span;
        char* is_stmt = (char*)realloc(n->is_stmt, (size_t)new_cap);
        if (is_stmt == NULL) {
            return ErrMemAllocFailed;
        }
        n->is_stmt = is_stmt;
        n->node_cap = new_cap;
    }

    int idx = n->node_len;
    n->kind[idx] = k;
    n->left[idx] = l;
    n->right[idx] = r;
    n->span[idx] = diag_last();
    n->is_stmt[idx] = 0;
    n->node_len++;
    return idx;
}


// 関数の情報のノードの初期化などの処理
void del_func_nodes(struct FuncNodes* self) {
    free(self->func_name_idx);
    free(self->param_idx);
    free(self->ret_ty_idx);
    free(self->body_start);
    free(self->generics);
}

int init_func_nodes(struct FuncNodes* self) {
    self->func_name_idx = MALLOC_NODE_IDX;
    self->param_idx =  MALLOC_NODE_IDX;
    if (self->func_name_idx == NULL || self->param_idx == NULL) {
        free(self->func_name_idx);
        free(self->param_idx);
        return ErrMemAllocFailed;
    }
    self->ret_ty_idx = MALLOC_NODE_IDX;
    if (self->ret_ty_idx == NULL) {
        free(self->func_name_idx);
        free(self->param_idx);
        return ErrMemAllocFailed;
    }

    self->body_start =  MALLOC_NODE_IDX;
    self->generics = MALLOC_NODE_IDX;

    if (self->body_start == NULL || self->generics == NULL) {
        del_func_nodes(self);
        return ErrMemAllocFailed;
    }

    self->node_cap = INIT_MALLOC_MEM_LEN;
    self->node_len = 0;
    return 0;
}

int push_func_nodes(
    struct FuncNodes* self, 
    const NodeIdx n, 
    const NodeIdx p, 
    const NodeIdx s,
    const NodeIdx ret_ty
) {
    if (self->node_cap <= self->node_len) {
        uint32_t new_cap = self->node_cap + INIT_MALLOC_MEM_LEN;

        REALLOC_NODE_IDX(name_idx, self->func_name_idx);
        if (name_idx == NULL) {
            return ErrMemAllocFailed;
        }
        REALLOC_NODE_IDX(param_idx, self->param_idx);
        if (param_idx == NULL) {
            self->func_name_idx = name_idx;
            return ErrMemAllocFailed;
        }
        REALLOC_NODE_IDX(ret_ty_idx, self->ret_ty_idx);
        if (ret_ty_idx == NULL) {
            self->func_name_idx = name_idx;
            self->param_idx = param_idx;
            return ErrMemAllocFailed;
        }
        REALLOC_NODE_IDX(body_start, self->body_start);
        if (body_start == NULL) {
            self->func_name_idx = name_idx;
            self->param_idx = param_idx;
            self->ret_ty_idx = ret_ty_idx;
            return ErrMemAllocFailed;
        }

        self->func_name_idx = name_idx;
        self->param_idx = param_idx;
        self->ret_ty_idx = ret_ty_idx;
        self->body_start = body_start;
        REALLOC_NODE_IDX(generics, self->generics);
        if (generics == NULL) {
            return ErrMemAllocFailed;
        }
        self->generics = generics;
        self->node_cap = new_cap;
    }
    uint32_t idx = self->node_len;
    self->func_name_idx[idx] = n;
    self->param_idx[idx] = p;
    self->body_start[idx] = s;
    self->ret_ty_idx[idx] = ret_ty;
    self->generics[idx] = UINT32_MAX;
    self->node_len++;
    return 0;
}


const char* get_node_kind_txt(const enum NodeKind kind) {
    static const char* const table[] = {
        [NumLiteral] = "number", [Add] = "+", [Sub] = "-", [Mul] = "*", [Div] = "/",
        [ScopeNode] = "scope", [Var] = "var", [DefVar] = "define var",
        [DefAllVar] = "def meta data", [Param] = "param",
        [ParamBranch] = "param branch", [NullParam] = "null param",
        [BlockParam] = "block param",
        [TyName] = "type name", [NullTy] = "null ty", [Ptr] = "ptr",
        [MemStack] = "mem stack", [PubTy] = "pub ty", [RetTy] = "ret ty",
        [ModifierTy] = "modifier ty", [ContrTy] = "contr ty", [OwnerTy] = "owner ty",
        [FieldGet] = "field get", [PathGet] = "path get", [CallExpr] = "call", [StructLit] = "struct literal",
        [FieldInit] = "field init", [Jmp] = "jmp", [Generic] = "generic", [GenericTy] = "generic ty", [InferTy] = "infer ty",
        [ScopeLabel] = "scope label",
        [Assign] = "assign",
        [AddrOf] = "address of", [Deref] = "deref", [DerefAssign] = "deref assign",
        [Shl] = "<<", [Shr] = ">>", [Eq] = "==", [Lt] = "<", [Gt] = ">", [Le] = "<=", [Ge] = ">=",
        [Not] = "!", [LogAnd] = "&&", [LogOr] = "||",
        [Ne] = "!=", [Mod] = "%",
        [OpAssign] = "op assign", [DerefOpAssign] = "deref op assign",
        [InlineAsm] = "inline asm", [AsmBegin] = "asm begin", [AsmEnd] = "asm end", [ChainGet] = "chain get",
        [AsmOperand] = "asm operand", [JmpCond] = "jmp cond",
    };
    const size_t i = (size_t)(unsigned char)kind;

    if (i >= sizeof(table) / sizeof(table[0]) || table[i] == NULL) {
        LOG_ERR("無効な範囲 -> %d", kind);
        exit(1);
    }

    return table[i];
}

// struct の定義の表
// static struct StructDef structs[MAX_STRUCTS];
// static int structs_len = 0;

// struct StructDef* find_struct(const char* name) {
//     for (int i = 0; i < structs_len; i++) {
//         if (strcmp(str_table_get(structs[i].name_idx), name) == 0) {
//             return &structs[i];
//         }
//     }
//     return NULL;
// }

// struct StructDef* add_struct(const NodeIdx name_idx) {
//     if (structs_len >= MAX_STRUCTS || find_struct(str_table_get(name_idx)) != NULL) {
//         LOG_ERR("structを追加できません(重複か上限): %s", str_table_get(name_idx));
//         exit(1);
//     }
//     struct StructDef* s = &structs[structs_len++];
//     memset(s, 0, sizeof(*s));
//     s->name_idx = name_idx;
//     return s;
// }

void set_stmt_span(struct Nodes* self, const NodeIdx node, struct Span first, struct Span last) {
    // 入れ子の文は内側で先に設定されるので、上書きしない
    if (node >= (NodeIdx)self->node_len || self->is_stmt[node]) {
        return;
    }
    first.end = last.end;
    self->span[node] = first;
    self->is_stmt[node] = 1;
}
