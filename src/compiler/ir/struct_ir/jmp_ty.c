#include "internal.h"


// ---- `jmp.cc` ----

// 比較式に書ける`jmp.cc`。符号つきと符号なしの2つ
static const struct {
    enum NodeKind node;
    enum JmpCc signed_cc;
    enum JmpCc unsigned_cc;
    const char* text;
} jmp_compares[] = {
    {Eq, CC_E, CC_E, "`==`には`jmp.e`(`jmp.z`)"},
    {Ne, CC_NE, CC_NE, "`!=`には`jmp.ne`(`jmp.nz`)"},
    {Lt, CC_L, CC_B, "`<`には`jmp.l`(符号なしは`jmp.b`)"},
    {Gt, CC_G, CC_A, "`>`には`jmp.g`(符号なしは`jmp.a`)"},
    {Le, CC_LE, CC_BE, "`<=`には`jmp.le`(符号なしは`jmp.be`)"},
    {Ge, CC_GE, CC_AE, "`>=`には`jmp.ge`(符号なしは`jmp.ae`)"},
};

static void emit_flags(struct IR* self, const enum InstructionKind k, const enum InstructionType ty,
    const NodeIdx left, const NodeIdx right) {
    emit(self, k, ty, self->val_idx_count++, left, right);
}

// 2つの式を同じ型で生成して、フラグを立てる
static void flags_of(struct IR* self, const enum InstructionKind k,
    const NodeIdx left, const NodeIdx right) {
    const enum InstructionType ty = operand_ty(
        unify_ty(natural_ty(self, left), natural_ty(self, right)));
    if (ty == IRT_I8) {
        if (k != IRK_CmpFlags) {
            FAIL("charの計算はできません(intかi64を使ってください)");
        }
        check_char_literal(self, left);
        check_char_literal(self, right);
    }
    const NodeIdx l = gen_as(self, ty, left);
    const NodeIdx r = gen_as(self, ty, right);
    emit_flags(self, k, ty, l, r);
}

int gen_cond_jmp(struct IR* self, const NodeIdx cond_idx, const uint32_t id, const uint32_t scope) {
    const struct Nodes* n = self->nodes;
    const NodeIdx expr = n->left[cond_idx];
    const enum JmpCc cc = (enum JmpCc)(n->right[cond_idx] & JMP_CC_MASK);
    const int as_value = (n->right[cond_idx] & JMP_AS_VALUE) != 0;
    const enum NodeKind kind = as_value ? Var : n->kind[expr];
    const NodeIdx left = n->left[expr];
    const NodeIdx right = n->right[expr];

    size_t compare = 0;
    const size_t compares_len = sizeof(jmp_compares) / sizeof(jmp_compares[0]);
    while (compare < compares_len && jmp_compares[compare].node != kind) {
        compare++;
    }

    if (compare < compares_len) {
        if (cc != jmp_compares[compare].signed_cc && cc != jmp_compares[compare].unsigned_cc) {
            FAIL("比較の記号と`jmp`の条件が合いません。%sを使います", jmp_compares[compare].text);
        }
        flags_of(self, IRK_CmpFlags, left, right);
    } else if (kind == Sub) {
        // `cmp a, b` は `a - b` と同じフラグを立てる
        flags_of(self, IRK_CmpFlags, left, right);
    } else if (kind == Add) {
        flags_of(self, IRK_AddFlags, left, right);
    } else if (kind == Mul && (cc == CC_O || cc == CC_NO)) {
        // `imul`のoverflowは符号つきの判定なので、符号なしの型では使えない
        const int ty = unify_ty(natural_ty(self, left), natural_ty(self, right));
        if (ty >= 0 && is_unsigned_ty((enum InstructionType)ty)) {
            FAIL("符号なしの型の掛け算には`jmp.o`と`jmp.no`を使えません");
        }
        flags_of(self, IRK_MulFlags, left, right);
    } else {
        // 値を0と比べる。このときoとcarryは立たないので、結果が決まってしまう
        if (cc == CC_O || cc == CC_NO) {
            FAIL("`jmp.o`と`jmp.no`の式は`a + b` `a - b` `a * b`のどれかです");
        }
        if (cc == CC_B || cc == CC_AE) {
            FAIL("`jmp.b`と`jmp.ae`の式は比較か`a - b` `a + b`です");
        }
        NodeIdx value;
        gen_natural(self, expr, &value);
        const enum InstructionType ty = operand_ty(natural_ty(self, expr));
        emit_flags(self, IRK_CmpFlags, ty, value, number(self, ty, "0"));
    }
    emit(self, IRK_Jcc, IRT_I32, (NodeIdx)cc, id, scope);
    return 0;
}
