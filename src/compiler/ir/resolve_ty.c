#include "ir.h"
#include "asmgen.h"

#include "mem_store/mem_store.h"

static int resolve_ty_name(const char* ty_name, enum InstructionType* out_ty) {
    if (ty_name == NULL || out_ty == NULL) {
        return -1;
    }
    if (strcmp(ty_name, "char") == 0) {
        *out_ty = IRT_I8;
        return 0;
    }
    if (strcmp(ty_name, "int") == 0) {
        *out_ty = IRT_I32;
        return 0;
    }
    if (strcmp(ty_name, "i64") == 0) {
        *out_ty = IRT_I64;
        return 0;
    }

    if (strcmp(ty_name, "u64") == 0) {
        *out_ty = IRT_U64;
        return 0;
    }

    if (strcmp(ty_name, "uint") == 0) {
        *out_ty = IRT_U32;
        return 0;
    }

    LOG_ERR("対応していない型です: %s", ty_name);
    return -1;
}

// 型のバイトサイズを取得する関数
int resolve_ty_byte(const enum OpSize s) {
    switch (s) {
        case DB:
            return 1;
        case DW:
            return 2;
        case DD:
            return 4;
        case DQ:
            return 8;
    }

    LOG_ERR("未知の型");
    exit(1);
}

enum OpSize resolve_ty_opsize(const enum InstructionType ty) {
    switch (ty) {
        case IRT_I32: return DD;
        case IRT_I64: return DQ;
        default:
            LOG_ERR("err");
            exit(1);
    }
}

NodeIdx make_ty_ir_node(struct IR* self, NodeIdx ty_idx, enum InstructionKind ir_kind) {
    if (self == NULL || self->nodes == NULL ||
        ty_idx >= (NodeIdx)self->nodes->node_len) {
        LOG_ERR("型ノードのidxが不正です: %s", get_node_kind_txt(self->nodes->kind[ty_idx]));
        return UINT32_MAX;
    }

    const struct Nodes* nodes = self->nodes;
    const NodeIdx val = self->val_idx_count;

    switch (nodes->kind[ty_idx]) {
        case TyName: {
            const NodeIdx ty_str_idx = nodes->left[ty_idx];
            enum InstructionType var_ty_kind;
            if (resolve_ty_name(str_table_get(ty_str_idx), &var_ty_kind) == -1) {
                return UINT32_MAX;
            }
            if (self->val_idx_count == UINT32_MAX) {
                LOG_ERR("IRの値idxが上限に達しました");
                return UINT32_MAX;
            }
            if (push_ssa_ir(
                    &self->ssa, ir_kind, var_ty_kind, val, ty_str_idx, 0) == -1) {
                LOG_ERR("IR命令の追加に失敗しました");
                return UINT32_MAX;
            }
            self->val_idx_count++;
            return val;
        }
        case Ptr:
        case MemStack: {
            const NodeIdx base_ty_idx = make_ty_ir_node(self, nodes->left[ty_idx], ir_kind);
            if (base_ty_idx == UINT32_MAX) {
                return UINT32_MAX;
            }
            if (self->val_idx_count == UINT32_MAX) {
                LOG_ERR("IRの値idxが上限に達しました");
                return UINT32_MAX;
            }

            enum InstructionType var_ty_kind;
            if (resolve_ty_name(str_table_get(base_ty_idx), &var_ty_kind) == -1) {
                return UINT32_MAX;
            }

            NodeIdx alloc_val;
            if (inject_stack_alloc(self, base_ty_idx, &alloc_val, resolve_ty_opsize(var_ty_kind), ir_kind) == -1) {
                LOG_ERR("スタック領域のIR生成に失敗しました");
                return UINT32_MAX;
            }
            self->val_idx_count++;
            return alloc_val;
        }
        case ContrTy:
        case OwnerTy:
            return make_ty_ir_node(self, nodes->left[ty_idx], ir_kind);
        default:
            LOG_ERR("型ノードではありません: node=%u kind=%s", ty_idx, get_node_kind_txt(nodes->kind[ty_idx]));
            return UINT32_MAX;
    }
}