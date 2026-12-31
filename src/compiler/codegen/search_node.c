/*
*  探索先のノードの種類を調べる
*/

#include "asmgen.h"
#include "ssa.h"
#include "node.h"
#include "asmgen_common.h"


/// 値 ID から定義命令を探し、その種類を調べる
enum OperandKind search_node_is_val(
    const struct Instructions* ir,
    const NodeIdx idx,
    NodeIdx* instruction_idx
) {
    if (idx == UINT32_MAX) {
        LOG_ERR("不正な値が入力されました、idx = %u", idx);
        exit(1);
    }

    for (NodeIdx i = 0; i < ir->ir_len; i++) {
        if (ir->val_idx[i] != idx) {
            continue;
        }

        switch (ir->kinds[i]) {
            case IRK_ConstNum:
                *instruction_idx = i;
                return OK_ConstNum;
            case IRK_Mov:
                *instruction_idx = i;
                return OK_ConstNum;
            case IRK_Add:
            case IRK_Sub:
            case IRK_Mul:
            case IRK_Div:
            case IRK_Shl: case IRK_Shr: case IRK_Eq: case IRK_Lt: case IRK_Gt: case IRK_Le: case IRK_Ge:
            case IRK_Ne: case IRK_Mod:
            case IRK_Load:
            case IRK_Call:
            case IRK_Addr:
            case IRK_LoadPtr:
                *instruction_idx = i;
                return OK_Idx;
            default:
                break;
        }
    }

    LOG_ERR("値の定義が見つかりません: idx -> %u", idx);
    exit(1);
}