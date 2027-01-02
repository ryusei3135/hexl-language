#include "ir.h"
#include "asmgen.h"

#include "mem_store/mem_store.h"

// 型の名前の一覧。同じ型に複数の名前があるときは、先の名前を表示に使う
static const struct {
    const char* name;
    enum InstructionType ty;
} scalar_types[] = {
    {"char", IRT_I8},
    {"i16", IRT_I16},
    {"u16", IRT_U16},
    {"int", IRT_I32},
    {"uint", IRT_U32},
    {"i64", IRT_I64},
    {"u64", IRT_U64},
    // x86-64なので、ポインタと同じ64bit
    {"isize", IRT_I64},
    {"usize", IRT_U64},
};

int find_scalar_ty(const char* name, enum InstructionType* out_ty) {
    for (size_t i = 0; i < sizeof(scalar_types) / sizeof(scalar_types[0]); i++) {
        if (strcmp(name, scalar_types[i].name) == 0) {
            *out_ty = scalar_types[i].ty;
            return 0;
        }
    }
    return -1;
}

const char* scalar_ty_name(const enum InstructionType ty) {
    for (size_t i = 0; i < sizeof(scalar_types) / sizeof(scalar_types[0]); i++) {
        if (scalar_types[i].ty == ty) {
            return scalar_types[i].name;
        }
    }
    return "int";
}

int is_unsigned_ty(const enum InstructionType ty) {
    return ty == IRT_U16 || ty == IRT_U32 || ty == IRT_U64;
}

uint32_t scalar_ty_size(const char* name) {
    enum InstructionType ty;
    if (find_scalar_ty(name, &ty) == -1) {
        return 0;
    }
    return (uint32_t)resolve_ty_byte(resolve_ty_opsize(ty));
}

int64_t parse_literal(const char* text) {
    return text[0] == '-' ? (int64_t)strtoll(text, NULL, 10) : (int64_t)strtoull(text, NULL, 10);
}

int resolve_ty_name(const NodeIdx ty_idx, enum InstructionType* out_ty) {
    const char* ty_name = str_table_get(ty_idx);

    if (ty_name == NULL || out_ty == NULL) {
        return -1;
    }
    if (find_scalar_ty(ty_name, out_ty) == 0) {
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

    LOG_ERR("未知の型 %d", s);
    exit(1);
}

enum OpSize resolve_ty_opsize(const enum InstructionType ty) {
    switch (ty) {
        case IRT_I8: return DB;
        case IRT_I16: return DW;
        case IRT_U16: return DW;
        case IRT_I32: return DD;
        case IRT_I64: return DQ;
        case IRT_U32: return DD;
        case IRT_U64: return DQ;
        default:
            LOG_ERR("err %d", ty);
            exit(1);
    }
}

// 数字や式などのノードにスタックに配置するノードを挟む
int wrap_with_stack_node(struct IR* self, const NodeIdx target) {
    const NodeIdx val = self->val_idx_count;
    if (push_ssa_ir(
            &self->ssa, IRK_Mem, IRT_STACK, target, 0, 0) < 0) {
        LOG_ERR("IR命令の追加に失敗しました");
        return UINT32_MAX;
    }

    self->val_idx_count++;
    return val;
}

// 式のノードを生成する
NodeIdx gen_calcul_ir_node(
    struct IR* self, 
    const enum InstructionKind k, 
    const NodeIdx ty_idx,
    const NodeIdx left,
    const NodeIdx right
) {
    if (self == NULL || self->nodes == NULL ||
        ty_idx >= (NodeIdx)self->nodes->node_len) {
        LOG_ERR("型ノードのidxが不正です: %u", ty_idx);
        return UINT32_MAX;
    }

    const struct Nodes* nodes = self->nodes;
    const NodeIdx val = self->val_idx_count;

    switch (nodes->kind[ty_idx]) {
        case TyName: {
            // StrTableからの参照を代入
            const NodeIdx ty_str_idx = nodes->left[ty_idx];
            enum InstructionType var_ty_kind;
            if (resolve_ty_name(ty_str_idx, &var_ty_kind) == -1) {
                return UINT32_MAX;
            }

            // 16bitの型は、範囲を超える数値を黙って切り捨てない
            if (k == IRK_Mov && (var_ty_kind == IRT_I16 || var_ty_kind == IRT_U16)) {
                const int64_t v = parse_literal(str_table_get(left));
                const int64_t min = var_ty_kind == IRT_I16 ? INT16_MIN : 0;
                const int64_t max = var_ty_kind == IRT_I16 ? INT16_MAX : UINT16_MAX;
                if (v < min || v > max) {
                    LOG_ERR("%sの範囲を超える数値です: %s",
                        scalar_ty_name(var_ty_kind), str_table_get(left));
                    return UINT32_MAX;
                }
            }

            if (self->val_idx_count == UINT32_MAX) {
                LOG_ERR("IRの値idxが上限に達しました");
                return UINT32_MAX;
            }
            if (push_ssa_ir(
                    &self->ssa, k, var_ty_kind, val, left, right) < 0) {
                LOG_ERR("IR命令の追加に失敗しました");
                return UINT32_MAX;
            }
            self->val_idx_count++;
            return val;
        }
        case Ptr:
            exit(1);
        default:
            LOG_ERR("jjjj %s node=%d", get_node_kind_txt(nodes->kind[ty_idx]), ty_idx);
            exit(1);
    }
}

// 関数の戻り値の型を処理するpubなどなら登録する
NodeIdx resolve_func_ret_ty(struct IR* self, const NodeIdx idx, const NodeIdx symbol_idx) {
    NodeIdx ret_idx = self->func_nodes->ret_ty_idx[idx];

    // 修飾と pub を外して中の型を調べる。修飾はまだコードに影響しない
    int is_pub = 0;
    while (self->nodes->kind[ret_idx] == PubTy || self->nodes->kind[ret_idx] == ModifierTy) {
        is_pub |= self->nodes->kind[ret_idx] == PubTy;
        ret_idx = self->nodes->left[ret_idx];
    }
    if (is_pub && push_global_def(&self->ssa, symbol_idx) == ErrMemAllocFailed) {
        return UINT32_MAX;
    }

    ret_idx = subst_ty(self, ret_idx);
    switch (self->nodes->kind[ret_idx]) {
        case GenericTy:
        case NullTy:
        case TyName:
        case MemStack:
        case Ptr:
            return ret_idx;
        default:
            LOG_ERR("戻り値に使えない型です: %s", get_node_kind_txt(self->nodes->kind[ret_idx]));
            return UINT32_MAX;
    }
}