/*
*  探索先のノードの種類を調べる
*/

#include "asmgen.h"
#include "ssa.h"


/// 探索先の種類を調べる
enum OperandKind search_node_is_val(const struct Instructions* ir, const NodeIdx idx) {
    if ((int)idx == -1) {
        LOG_ERR("不正な値が入力されました、idx = %d", idx);
    }
    switch (ir->kinds[idx]) {
        case IRK_ConstNum:
            return OK_ConstNum;
        case IRK_Add:
        case IRK_Sub:
        case IRK_Mul:
        case IRK_Div:
        case IRK_Mov:
            return OK_Idx;
        default:
            LOG_ERR("無効な種類 %d: idx -> %d", ir->kinds[idx], idx);
            exit(1);
    }
}