#include "internal.h"


#define MAX_ASM_OPERANDS 8

int gen_asm_begin(struct IR* self, const NodeIdx begin, const NodeIdx end) {
    const struct Nodes* n = self->nodes;
    NodeIdx names[MAX_ASM_OPERANDS];
    uint32_t bases[MAX_ASM_OPERANDS];
    int slots[MAX_ASM_OPERANDS];
    enum InstructionType types[MAX_ASM_OPERANDS];
    int len = 0;

    // 値の計算はレジスタを使うので、asmブロックに入る前にすべて済ませる
    for (NodeIdx i = begin + 1; i < end; i++) {
        const NodeIdx stmt = self->scopes->idxs[i];
        if (n->kind[stmt] == AsmEnd) {
            break;
        }
        if (n->kind[stmt] != AsmOperand) {
            continue;
        }
        diag_set(n->span[stmt]);
        const NodeIdx name = n->left[stmt];
        const NodeIdx var = n->right[stmt];
        const char* var_name = str_table_get(n->left[var]);
        const int is_imm = n->kind[var] == NumLiteral;
        const int slot = is_imm ? -1 : find_var(self->var_table, n->left[var]);
        if (!is_imm && slot < 0) {
            FAIL("未定義の変数です: %s", var_name);
        }
        if (len >= MAX_ASM_OPERANDS) {
            FAIL("`asm`のオペランドは%d個までです", MAX_ASM_OPERANDS);
        }
        for (int k = 0; k < len; k++) {
            if (strcmp(str_table_get(names[k]), str_table_get(name)) == 0) {
                FAIL("オペランドの名前が重複しています: %s", str_table_get(name));
            }
            if (!is_imm && slots[k] == slot) {
                FAIL("同じ変数を2つのオペランドに指定できません: %s", var_name);
            }
        }
        const int kind = is_imm ? -1 : self->var_table->var_struct[slot];
        const uint32_t ptr_ty = is_imm ? 0 : self->var_table->var_ptr[slot];
        if (is_imm) {
            // 数値はレジスタを使わず、即値としてそのまま埋め込む
            types[len] = IRT_I64;
            bases[len] = n->left[var];
        } else if (kind >= 0) {
            FAIL("構造体は`asm`のオペランドにできません: %s", var_name);
        } else if (IS_VAR_MUT(kind)) {
            // mut変数はその場所を読み書きする
            types[len] = (enum InstructionType)VAR_MUT(kind);
            bases[len] = self->var_table->var_def_idx[slot];
        } else {
            // それ以外は値のコピーを渡すので、書き換えても変数は変わらない
            NodeIdx value;
            if (ptr_ty != 0) {
                gen_ptr_value(self, ptr_ty, var, &value);
                types[len] = IRT_I64;
            } else {
                types[len] = operand_ty(natural_ty(self, var));
                value = gen_as(self, types[len], var);
            }
            bases[len] = alloc_object(self, 8);
            emit(self, IRK_Store, types[len], bases[len], 0, value);
        }
        names[len] = name;
        slots[len] = slot;
        len++;
    }

    emit(self, IRK_AsmBegin, IRT_I32, UINT32_MAX, 0, 0);
    for (int k = 0; k < len; k++) {
        emit(self, IRK_AsmOperand, types[k], slots[k] < 0 ? ASM_IMM : UINT32_MAX, bases[k], names[k]);
    }
    return 0;
}
