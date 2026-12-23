#include "parse.h"
#include "expr.h"


int parse_scope_expr(struct Parser* self) {
    const struct Tkn* token = current_tkn(self);
    if (token == NULL || token->kind != TK_LBrace) {
        LOG_ERR("{がない");
        return PE_NotFoundLBraceScopeStart;
    }

    advance_tkn(self);
    const int scope_start = self->scopes.len;

    for (;;) {
        token = current_tkn(self);
        TryNull(token);

        switch (token->kind) {
            case TK_RET:
                advance_tkn(self);
                NodeIdx expr_idx = parse_expr_add(self);
                if (expr_idx == UINT32_MAX) {
                    return -1;
                }
                int result = push_nodes(&self->nodes, Return, expr_idx, get_current_func_ret_idx(&self->func_nodes));
                if (result == ErrMemAllocFailed) {
                    return ErrMemAllocFailed;
                }
                if ((result = push_scopes(&self->scopes, (NodeIdx)result)) < 0) {
                    return result;
                }
                break;
            case TK_Ident:
                const NodeIdx name_idx = token->val_idx;
                const struct Tkn* tkn = next_tkn(self);
                switch (tkn->kind) {
                    case TK_Colon:
                        advance_tkn(self);
                        NodeIdx ty_idx = parse_ty_node(self);
                        if (current_tkn(self)->kind != TK_Equal) {
                            LOG_ERR("JJJ");
                            exit(1);
                        }
                        advance_tkn(self);
                        NodeIdx val_idx = parse_expr_add(self);
                        const int def_idx = push_nodes(&self->nodes, DefVar, name_idx, ty_idx);
                        // 変数の型と名前のセットと、値のidxがセットになったノード
                        const int result = push_nodes(&self->nodes, DefAllVar, def_idx, val_idx);
                        int scope_result;

                        if ((scope_result = push_scopes(&self->scopes, (NodeIdx)result)) < 0) {
                            return scope_result;
                        }
                        break;
                    default:
                        LOG_ERR("kkk");
                        exit(1);
                }
                break;
            case TK_RBrace:
                advance_tkn(self);
                const int scope_len = self->scopes.len - scope_start;
                int scope_node = push_nodes(
                    &self->nodes, ScopeNode, (NodeIdx)scope_start, (NodeIdx)scope_len);

                return scope_node;
            default:
                LOG_ERR("対応していないトークン %s", TK_NAME[token->kind]);
                return -1;
        }
    }
}