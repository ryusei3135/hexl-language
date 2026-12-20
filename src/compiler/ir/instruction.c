/*
* irで使う構造体などの初期化とメモリ解放する関数群
*/


#include "ssa.h"
#include "ir.h"


// ssa
static void del_instructions(struct Instructions* ir) {
    free(ir->left_idx);
    free(ir->right_idx);
    free(ir->val_idx);
    free(ir->kinds);
    free(ir->types);
}


static int init_instructions(struct Instructions* ir) {
    ir->kinds = NULL;
    ir->types = NULL;
    ir->val_idx = NULL;
    ir->left_idx = NULL;
    ir->right_idx = NULL;
    ir->ir_len = 0;
    ir->ir_cap = 0;
    ir->kinds = (enum InstructionKind*)malloc(sizeof(enum InstructionKind) * INIT_MALLOC_MEM_LEN);
    ir->types = (enum InstructionType*)malloc(sizeof(enum InstructionType) * INIT_MALLOC_MEM_LEN);
    ir->val_idx = (NodeIdx*)malloc(sizeof(NodeIdx) * INIT_MALLOC_MEM_LEN);
    ir->left_idx = (NodeIdx*)malloc(sizeof(NodeIdx) * INIT_MALLOC_MEM_LEN);
    ir->right_idx = (NodeIdx*)malloc(sizeof(NodeIdx) * INIT_MALLOC_MEM_LEN);

    if (ir->kinds == NULL || ir->types == NULL || ir->left_idx == NULL ||
        ir->right_idx == NULL || ir->val_idx == NULL) {
        LOG_ERR("メモリの確保失敗");
        del_instructions(ir);
        return -1;
    }

    ir->ir_cap = INIT_MALLOC_MEM_LEN;
    ir->ir_len = 0;

    return 0;
}


int push_ssa_ir(
    struct Instructions* ssa,
    enum InstructionKind k,
    enum InstructionType t,
    const NodeIdx val,
    const NodeIdx l,
    const NodeIdx r
) {
    if (ssa == NULL || ssa->ir_len > ssa->ir_cap) {
        return -1;
    }
    if (ssa->ir_len == ssa->ir_cap) {
        if (ssa->ir_cap > UINT32_MAX - INIT_MALLOC_MEM_LEN) {
            return -1;
        }
        uint32_t new_cap = ssa->ir_cap + INIT_MALLOC_MEM_LEN;

        REALLOC_NODE_IDX(val_idx, ssa->val_idx);
        if (val_idx == NULL) {
            return -1;
        }
        ssa->val_idx = val_idx;

        REALLOC_NODE_IDX(left_idx, ssa->left_idx);
        if (left_idx == NULL) {
            return -1;
        }
        ssa->left_idx = left_idx;

        REALLOC_NODE_IDX(right_idx, ssa->right_idx);
        if (right_idx == NULL) {
            return -1;
        }
        ssa->right_idx = right_idx;

        enum InstructionKind* kinds = (enum InstructionKind*)realloc(
            ssa->kinds, sizeof(enum InstructionKind) * (size_t)new_cap);
        if (kinds == NULL) {
            return -1;
        }
        ssa->kinds = kinds;

        enum InstructionType* types = (enum InstructionType*)realloc(
            ssa->types, sizeof(enum InstructionType) * (size_t)new_cap);
        if (types == NULL) {
            return -1;
        }

        ssa->types = types;
        ssa->ir_cap = new_cap;
    }
    uint32_t len = ssa->ir_len;
    ssa->val_idx[len] = val;
    ssa->left_idx[len] = l;
    ssa->right_idx[len] = r;
    ssa->kinds[len] = k;
    ssa->types[len] = t;
    ssa->ir_len++;
    return 0;
}


// ここで、パーサーで作った情報はすべて解放する
void del_IR(struct IR* ir) {
    del_instructions(&ir->ssa);
    del_nodes(ir->nodes);
    del_scopes(ir->scopes);
    del_func_nodes(ir->func_nodes);
}


int init_IR(struct IR* ir, struct Nodes* n, struct Scopes* s, struct FuncNodes* f) {
    // 確保が失敗した場合、パーサーで作成したメモリをすべて解放する
    // だがパーサー本体は海保しない
    if (init_instructions(&ir->ssa) == -1) {
        del_nodes(n);
        del_scopes(s);
        del_func_nodes(f);
        return -1;
    }
    ir->nodes = n;
    ir->scopes = s;
    ir->func_nodes = f;
    ir->val_idx_count = 0;
    return 0;
}