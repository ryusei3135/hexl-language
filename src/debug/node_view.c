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


static void print_param_tree(
    const struct Nodes* nodes,
    NodeIdx idx,
    int depth,
    const char* edge
) {
    for (int i = 0; i < depth; i++) {
        printf("  ");
    }
    if (edge != NULL) {
        printf("%s: ", edge);
    }

    if (idx >= (NodeIdx)nodes->node_len) {
        printf("<invalid node #%u>\n", idx);
        return;
    }

    switch (nodes->kind[idx]) {
        case ParamBranch:
            printf("ParamBranch [#%u]\n", idx);
            print_param_tree(nodes, nodes->left[idx], depth + 1, "left");
            print_param_tree(nodes, nodes->right[idx], depth + 1, "right");
            break;
        case Param: {
            const char* name = str_table_get(nodes->left[idx]);
            const NodeIdx type_idx = nodes->right[idx];
            printf("Param [#%u] name=%s type=", idx, name != NULL ? name : "<invalid>");
            if (type_idx < (NodeIdx)nodes->node_len) {
                printf("%s", node_kind_name(nodes->kind[type_idx]));
                if (nodes->kind[type_idx] == TyName) {
                    const char* type_name = str_table_get(nodes->left[type_idx]);
                    printf("(%s)", type_name != NULL ? type_name : "<invalid>");
                }
                printf(" [#%u]\n", type_idx);
            } else {
                printf("<invalid node #%u>\n", type_idx);
            }
            break;
        }
        case NullParam:
            printf("NullParam [#%u]\n", idx);
            break;
        default:
            printf("%s [#%u]\n", node_kind_name(nodes->kind[idx]), idx);
            break;
    }
}

void print_func_node(const struct FuncNodes* func_nodes, const struct Nodes* nodes) {
    for (uint32_t i = 0; i < func_nodes->node_len; i++) {
        const char* val = str_table_get(func_nodes->func_name_idx[i]);
        printf("Function[%u]: %s\n", i, val != NULL ? val : "<invalid>");
        print_param_tree(nodes, func_nodes->param_idx[i], 1, "params");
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