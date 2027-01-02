#include "debug.h"
#include "node.h"
#include "ssa.h"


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
        case BlockParam: return "BlockParam";
        case NullParam: return "NullParam";
        case TyName: return "TyName";
        case Ptr: return "Ptr";
        case ModifierTy: return "modifier ty";
        case MemStack: return "mem stack";
        case MemStatic: return "mem static";
        case PubTy: return "pub ty";
        case RetTy: return "RetTy";
        case LabelTy: return "label ty";
        case ContrTy: return "ContrTy";
        case OwnerTy: return "OwnerTy";
        case Generic: return "generic";
        case Label: return "label";
        case Jmp: return "jmp";
        case ScopeLabel: return "scope label";
        case GenericTy: return "GenericTy";
        case InferTy: return "InferTy";
        case Assign: return "assign";
        case AddrOf: return "address of";
        case Deref: return "deref";
        case DerefAssign: return "deref assign";
        case Shl: return "shl";
        case Shr: return "shr";
        case Eq: return "eq";
        case Lt: return "lt";
        case Gt: return "gt";
        case Le: return "le";
        case Ge: return "ge";
        case Ne: return "ne";
        case Mod: return "mod";
        case Not: return "not";
        case LogAnd: return "and";
        case LogOr: return "or";
        case OpAssign: return "op assign";
        case DerefOpAssign: return "deref op assign";
        case InlineAsm: return "inline asm";
        case AsmBegin: return "asm begin";
        case AsmEnd: return "asm end";
        case AsmOperand: return "asm operand";
        case JmpCond: return "jmp cond";
        default: return "Unknown";
    }
}

static const char* instruction_kind_name(enum InstructionKind kind) {
    switch (kind) {
        case IRK_Add: return "add";
        case IRK_Sub: return "sub";
        case IRK_Mul: return "mul";
        case IRK_Div: return "div";
        case IRK_Mov: return "mov";
        case IRK_Ret: return "ret";
        case IRK_Mem: return "mem";
        case IRK_Label: return "label";
        case IRK_END_FUNC: return "end";
        case IRK_Load: return "load";
        case IRK_Store: return "store";
        case IRK_Param: return "param";
        case IRK_Arg: return "arg";
        case IRK_ArgAddr: return "arg.addr";
        case IRK_Call: return "call";
        case IRK_Jmp: return "jmp";
        case IRK_JmpIf: return "jmp.cond";
        case IRK_Addr: return "addr";
        case IRK_LoadPtr: return "load.ptr";
        case IRK_StorePtr: return "store.ptr";
        case IRK_Shl: return "shl";
        case IRK_Shr: return "shr";
        case IRK_Eq: return "eq";
        case IRK_Lt: return "lt";
        case IRK_Gt: return "gt";
        case IRK_Le: return "le";
        case IRK_Ge: return "ge";
        case IRK_Ne: return "ne";
        case IRK_Asm: return "asm";
        case IRK_AsmBegin: return "asm begin";
        case IRK_AsmEnd: return "asm end";
        case IRK_AsmOperand: return "asm operand";
        case IRK_CmpFlags: return "cmp.flags";
        case IRK_AddFlags: return "add.flags";
        case IRK_MulFlags: return "mul.flags";
        case IRK_Jcc: return "jcc";
        case IRK_Mod: return "mod";
        default: return "unknown";
    }
}

static const char* instruction_type_name(enum InstructionType type) {
    switch (type) {
        case IRT_I8: return "char";
        case IRT_I64: return "i64";
        case IRT_I16: return "i16";
        case IRT_U16: return "u16";
        case IRT_U32: return "u32";
        case IRT_U64: return "u64";
        case IRT_I32: return "i32";
        case IRT_STACK: return "[stack]";
        case IRT_STATIC: return "[static]";
        default: return "unknown";
    }
}


static void print_param_tree(
    const struct Nodes*restrict nodes,
    NodeIdx idx,
    int depth,
    const char*restrict edge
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

void print_func_node(const struct FuncNodes*restrict func_nodes, const struct Nodes*restrict nodes) {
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
            printf("node var name %s left=%u, right=%u\n", 
                val, 
                nodes->left[i], 
                nodes->right[i]);
            continue;
        }
        printf("Node[%d]: kind=%s, left=%u, right=%u\n",
            i,
            node_kind_name(nodes->kind[i]),
            nodes->left[i],
            nodes->right[i]);
    }
}

void print_ir(const struct Instructions* instructions) {
    for (uint32_t i = 0; i < instructions->ir_len; i++) {
        const char* kind = instruction_kind_name(instructions->kinds[i]);
        const char* type = instruction_type_name(instructions->types[i]);
        const NodeIdx value = instructions->val_idx[i];
        const NodeIdx left = instructions->left_idx[i];
        const NodeIdx right = instructions->right_idx[i];

        switch (instructions->kinds[i]) {
            case IRK_Mov: {
                const char* literal = str_table_get(left);
                printf("IR[%u] v%u = %s.%s %s\n",
                    i, value, kind, type, literal != NULL ? literal : "<invalid literal>");
                break;
            }
            case IRK_Add:
            case IRK_Sub:
            case IRK_Mul:
            case IRK_Div:
            case IRK_Shl:
            case IRK_Shr:
            case IRK_Eq:
            case IRK_Lt:
            case IRK_Gt:
            case IRK_Le:
            case IRK_Ge:
            case IRK_Ne:
            case IRK_Mod:
                printf("IR[%u] v%u = %s.%s v%u, v%u\n",
                    i, value, kind, type, left, right);
                break;
            case IRK_CmpFlags:
            case IRK_AddFlags:
            case IRK_MulFlags:
                printf("IR[%u] %s.%s v%u, v%u\n", i, kind, type, left, right);
                break;
            case IRK_Jcc:
                printf("IR[%u] %s cc=%u label=%u.%u\n", i, kind, value, right, left);
                break;
            case IRK_Asm:
                printf("IR[%u] asm \"%s\"\n", i, str_table_get(left));
                break;
            case IRK_Ret:
                printf("IR[%u] %s.%s v%u\n", i, kind, type, left);
                break;
            default:
                printf("IR[%u] %s.%s val=%u left=%u right=%u\n",
                    i, kind, type, value, left, right);
                break;
        }
    }
}