#include "debug.h"
#include "node.h"



static const char* node_kind_name(enum NodeKind kind) {
    switch (kind) {
        case NumLiteral: return "NumLiteral";
        case Add: return "Add";
        case Sub: return "Sub";
        case Mul: return "Mul";
        case Div: return "Div";
        case ScopeNode: return "ScopeNode";
        case Var: return "Var";
        case DefVar: return "DefVar";
        case DefAllVar: return "DefAllVar";
        case Param: return "Param";
        case ParamBranch: return "ParamBranch";
        case NullParam: return "NullParam";
        case Return: return "Return";
        case TyName: return "TyName";
        case Ptr: return "Ptr";
        case ContrTy: return "ContrTy";
        case OwnerTy: return "OwnerTy";
        default: return "Unknown";
    }
}

void print_nodes(const struct Nodes* nodes) {
    for (int i = 0; i < nodes->node_len; i++) {
        if (nodes->kind[i] == TyName || nodes->kind[i] == DefVar) {
            const char* val = str_table_get(nodes->left[i]);
            printf("node var name %s\n", val);
            continue;
        }
        printf("Node[%d]: kind=%s, left=%u, right=%u\n",
            i,
            node_kind_name(nodes->kind[i]),
            nodes->left[i],
            nodes->right[i]);
    }
}