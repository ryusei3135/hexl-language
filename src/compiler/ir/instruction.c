/*
* irで使う構造体などの初期化とメモリ解放する関数群
*/


#include "ssa.h"
#include "ir.h"
#include "asmgen.h"
#include "def_tables/def_tables.h"


// スタックフレームのメモリを解放
static void del_stack_frame(struct Instructions* self) {
    for (uint32_t idx = 0; idx < self->stack_frame_cap;idx++) {
        free(self->stack_frame[idx]);
    }
    free(self->stack_frame);
}

// ssa
static void del_instructions(struct Instructions* self) {
    free(self->left_idx);
    free(self->right_idx);
    free(self->val_idx);
    free(self->kinds);
    free(self->types);
    free(self->spans);

    free(self->global_def_list);

    del_stack_frame(self);
}

// `Instruction`のスタックフレームを初期化
static int init_ir_stack_frame(struct Instructions* self) {
    self->stack_frame = malloc(sizeof(enum OpSize *) * INIT_MALLOC_MEM_LEN);
    if (self->stack_frame == NULL) {
        return ErrMemAllocFailed;
    }
    for (size_t i = 0; i < INIT_MALLOC_MEM_LEN; i++) {
        self->stack_frame[i] = malloc(sizeof(enum OpSize) * 8);
        if (self->stack_frame[i] == NULL) {
            self->stack_frame_cap = i;
            return ErrMemAllocFailed;
        }
    }

    self->stack_frame_cap = INIT_MALLOC_MEM_LEN;
    self->stack_frame_len = -1;
    self->alloc_len = 8;
    self->alloc_counter = 0;
    return 0;
}

static int init_instructions(struct Instructions* ir) {
    ir->ir_len = 0;
    ir->ir_cap = 0;
    ir->kinds = (enum InstructionKind*)malloc(sizeof(enum InstructionKind) * INIT_MALLOC_MEM_LEN);
    ir->types = (enum InstructionType*)malloc(sizeof(enum InstructionType) * INIT_MALLOC_MEM_LEN);
    ir->val_idx = MALLOC_NODE_IDX;
    ir->left_idx = MALLOC_NODE_IDX;
    ir->right_idx = MALLOC_NODE_IDX;
    ir->spans = (struct Span*)malloc(sizeof(struct Span) * INIT_MALLOC_MEM_LEN);

    if (ir->kinds == NULL || ir->types == NULL || ir->left_idx == NULL ||
        ir->right_idx == NULL || ir->val_idx == NULL || ir->spans == NULL) {
        LOG_ERR("メモリの確保失敗");
        del_instructions(ir);
        return ErrMemAllocFailed;
    }

    ir->global_def_list = MALLOC_NODE_IDX;
    ir->global_list_cap = INIT_MALLOC_MEM_LEN;
    ir->global_list_len = 0;

    if (ir->global_def_list == NULL) {
        del_instructions(ir);
        return ErrMemAllocFailed;
    }

    if (init_ir_stack_frame(ir) == ErrMemAllocFailed) {
        del_instructions(ir);
        return ErrMemAllocFailed;
    }

    ir->ir_cap = INIT_MALLOC_MEM_LEN;
    ir->ir_len = 0;

    return 0;
}


int push_ssa_ir(
    struct Instructions* self,
    enum InstructionKind k,
    enum InstructionType t,
    const NodeIdx val,
    const NodeIdx l,
    const NodeIdx r
) {
    if (self == NULL || self->ir_len > self->ir_cap) {
        return -1;
    }
    if (self->ir_len == self->ir_cap) {
        if (self->ir_cap > UINT32_MAX - INIT_MALLOC_MEM_LEN) {
            return -1;
        }
        uint32_t new_cap = self->ir_cap + INIT_MALLOC_MEM_LEN;

        REALLOC_NODE_IDX(val_idx, self->val_idx);
        if (val_idx == NULL) {
            return -1;
        }
        self->val_idx = val_idx;

        REALLOC_NODE_IDX(left_idx, self->left_idx);
        if (left_idx == NULL) {
            return -1;
        }
        self->left_idx = left_idx;

        REALLOC_NODE_IDX(right_idx, self->right_idx);
        if (right_idx == NULL) {
            return -1;
        }
        self->right_idx = right_idx;

        enum InstructionKind* kinds = (enum InstructionKind*)realloc(
            self->kinds, sizeof(enum InstructionKind) * (size_t)new_cap);
        if (kinds == NULL) {
            return -1;
        }
        self->kinds = kinds;

        enum InstructionType* types = (enum InstructionType*)realloc(
            self->types, sizeof(enum InstructionType) * (size_t)new_cap);
        if (types == NULL) {
            return -1;
        }

        self->types = types;

        struct Span* spans = (struct Span*)realloc(self->spans, sizeof(struct Span) * (size_t)new_cap);
        if (spans == NULL) {
            return -1;
        }
        self->spans = spans;
        self->ir_cap = new_cap;
    }

    uint32_t len = self->ir_len;
    self->val_idx[len] = val;
    self->left_idx[len] = l;
    self->right_idx[len] = r;
    self->kinds[len] = k;
    self->types[len] = t;
    self->spans[len] = diag_current();
    self->ir_len++;
    return 0;
}

// グローバルな定義のリスト def_idxはstr_tableのidx
// メモリ確保が失敗したばあいメモリの解放はdelでやる
int push_global_def(struct Instructions* self, const NodeIdx def_idx) {
    if (self->global_list_cap <= self->global_list_len) {
        int new_cap = self->global_list_cap + INIT_MALLOC_MEM_LEN;
        REALLOC_NODE_IDX(list, self->global_def_list);
        if (list == NULL) {
            return -1;
        }
        self->global_def_list = list;
        self->global_list_cap = new_cap;
    }
    self->global_def_list[self->global_list_len] = def_idx;
    self->global_list_len++;
    return 0;
}

// 新しくスタックフレームを作成する
int make_new_stack_frame(struct Instructions* self) {
    self->stack_frame_len++;

    if (self->stack_frame_cap <= self->stack_frame_len) {
        size_t new_cap = self->stack_frame_cap + INIT_MALLOC_MEM_LEN;
        enum OpSize** tmp = realloc(self->stack_frame, sizeof(enum OpSize*) * new_cap);
        if (tmp == NULL) {
            return ErrMemAllocFailed;
        }
        self->stack_frame = tmp;

        for (size_t i = self->stack_frame_cap; i < new_cap; i++) {
            self->stack_frame[i] = malloc(sizeof(enum OpSize) * 8);
            if (self->stack_frame[i] == NULL) {
                self->stack_frame_cap = i;
                return ErrMemAllocFailed;
            }
        }
        self->stack_frame_cap = new_cap;
    }

    self->alloc_counter = 0;
    self->alloc_len = 8;
    self->stack_frame_idx = -1;
    return 0;
}

// stackのサイズとアライメントを調整する
int get_stack_frame_idx(struct Instructions* self, const enum OpSize new_size) {
    self->alloc_counter++;

    enum OpSize* now_frame = self->stack_frame[self->stack_frame_len];
    if (self->stack_frame_idx == -1) {
        self->alloc_len += resolve_ty_byte(new_size);
        self->stack_frame_idx = 0;
        
        now_frame[self->stack_frame_idx] = new_size;
        return self->stack_frame_idx;
    }
    if (now_frame[self->stack_frame_idx] == new_size) {
        self->alloc_len += resolve_ty_byte(new_size);
        return self->stack_frame_idx;
    }
    // 前回の方がおおきいなら、新しく作る
    else if (now_frame[self->stack_frame_idx] > new_size) {
        self->alloc_len += resolve_ty_byte(new_size);
        self->stack_frame_idx++;
        // 1フレームは8要素ずつ確保しているので、足りなくなる前に広げる
        if (self->stack_frame_idx % 8 == 0) {
            now_frame = realloc(now_frame, sizeof(enum OpSize) * (size_t)(self->stack_frame_idx + 8));
            if (now_frame == NULL) {
                LOG_ERR("メモリの確保失敗");
                exit(1);
            }
            self->stack_frame[self->stack_frame_len] = now_frame;
        }
        now_frame[self->stack_frame_idx] = new_size;
        return self->stack_frame_idx;
    }
    // 前回よりも今回の方がおおきいなら、アライメントを調整する
    else if (now_frame[self->stack_frame_idx] < new_size) {
        for (int idx = 0; idx <= self->stack_frame_idx; idx++) {
            now_frame[idx] = new_size;
        }
        self->alloc_len = 8 + self->alloc_counter * resolve_ty_byte(new_size);
        return self->stack_frame_idx;
    }

    LOG_ERR("ここは絶対実行されない");
    exit(1);
}


void del_IR_unit(struct IR* self) {
    del_instructions(&self->ssa);
    del_var_table(self->var_table);
    free(self->var_table);
    self->var_table = NULL;
}

// ここで、パーサーで作った情報はすべて解放する
void del_IR(struct IR* self) {
    del_instructions(&self->ssa);
    del_nodes(self->nodes);
    del_scopes(self->scopes);
    del_func_nodes(self->func_nodes);
    del_var_table(self->var_table);
    del_struct_def_node(self->struct_def_node);
    free(self->var_table);
    self->var_table = NULL;
    free(self->instances);
    self->instances = NULL;
}


int init_IR(struct IR*restrict self, struct Nodes*restrict n, struct Scopes*restrict s, struct FuncNodes*restrict f, struct StructDefNodes*restrict sn) {
    // 確保が失敗した場合、パーサーで作成したメモリをすべて解放する
    // だがパーサー本体は海保しない
    if (init_instructions(&self->ssa) == ErrMemAllocFailed) {
        del_nodes(n);
        del_scopes(s);
        del_func_nodes(f);
        del_struct_def_node(sn);
        return ErrMemAllocFailed;
    }

    // var_table はポインタなので、使う前に本体を確保する
    self->var_table = calloc(1, sizeof(*self->var_table));
    if (self->var_table == NULL || init_var_table(self->var_table) == ErrMemAllocFailed) {
        free(self->var_table);
        self->var_table = NULL;
        del_instructions(&self->ssa);
        del_nodes(n);
        del_scopes(s);
        del_func_nodes(f);
        del_struct_def_node(sn);
        return ErrMemAllocFailed;
    }
    self->nodes = n;
    self->scopes = s;
    self->func_nodes = f;
    self->struct_def_node = sn;
    // スコープ内で使うスタックを数える
    self->val_idx_count = 0;
    self->instances = NULL;
    self->instance_len = 0;
    self->instance_cap = 0;
    self->instance = -1;
    self->func_begin = 0;
    self->func_end = UINT32_MAX;
    self->instance_done = 0;
    self->static_sizes = 0;
    return 0;
}