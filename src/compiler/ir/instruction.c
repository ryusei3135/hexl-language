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
}


static int init_instructions(struct Instructions* ir) {
    #define MALLOC_IDXS (NodeIdx*)malloc(sizeof(NodeIdx) * INIT_MALLOC_MEM_LEN)

    ir->kinds = (enum InstructionKind*)malloc(sizeof(enum InstructionKind) * INIT_MALLOC_MEM_LEN);
    if (ir->kinds == NULL) {
        free(ir->kinds);
        return -1;
    }

    ir->val_idx = MALLOC_IDXS;
    ir->left_idx = MALLOC_IDXS;
    ir->right_idx = MALLOC_IDXS;

    if (ir->left_idx == NULL || ir->right_idx == NULL || ir->val_idx == NULL) {
        LOG_ERR("メモリの確保失敗");
        // すべてのメモリの解放
        del_instructions(ir);
        return -1;
    }

    ir->ir_cap = INIT_MALLOC_MEM_LEN;
    ir->ir_len = 0;

    return 0;

    #undef MALLOC_IDXS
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
    return 0;
}