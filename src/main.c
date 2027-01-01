

#include "common.h"
#include "parse.h"
#include "compiler/lex/lex.h"
#include "assembler/as.h"
#include "parse.h"
#include "ir.h"
#include "asmgen.h"
#include "debug/debug.h"
#include "compiler/module/module.h"

#include <sys/stat.h>

// str の末尾が suffix と一致すれば 1（真）、一致しなければ 0（偽）を返す
static int ends_with(const char *str, const char *suffix) {
    if (!str || !suffix) return 0; // NULLチェック

    size_t str_len = strlen(str);
    size_t suffix_len = strlen(suffix);

    // 検索したい末尾文字列の方が長い場合は一致しない
    if (suffix_len > str_len) {
        return 0;
    }

    // 文字列の「全体の長さ - 末尾の長さ」の位置から比較する
    return strcmp(str + str_len - suffix_len, suffix) == 0;
}

static int write_asm_code(struct AsmGen* result, const enum EmitCodeKind kind) {
    if (kind == EK_ByteCodeElfX64) {
        FILE *fp = fopen("a.out", "wb");
        if (fp == NULL) {
            perror("a.out");
            return 1;
        }
        const int ok =
            fwrite(result->hdr_code, sizeof(char), result->hdr_code_len, fp) == result->hdr_code_len &&
            fwrite(result->asm_code, sizeof(char), result->asm_code_len, fp) == result->asm_code_len;
        if (fclose(fp) != 0 || !ok || chmod("a.out", 0755) != 0) {
            perror("a.out");
            return 1;
        }
        return 0;
    }

    FILE *fp = fopen("a.s", "w");
    if (fp == NULL) {
        perror("a.s");
        return 1;
    }
    // 配列の要素5個分をまとめて書き込む
    fwrite(result->asm_code, sizeof(char), result->asm_code_len, fp);
    fclose(fp);
    return 0;
}

static int run(const struct Program* program, const enum EmitCodeKind emit_kind) {
    struct Parser parser_data = {0};
    if (init_parser(&parser_data, program->tkns, program->tkns_len) == -1) {
        del_str_table();
        return -1;
    }

    diag_use_tokens(program->spans, &parser_data.idx, &parser_data.tkns_len);
    parser(&parser_data);
    diag_end_tokens();
    // print_nodes(&parser_data.nodes);
    // print_func_node(&parser_data.func_nodes, &parser_data.nodes);

    struct IR ir;
    // irを初期化 IRの処理が終わるまで、nodeなどのメモリは解放してはいけない
    int r = init_IR(
        &ir, 
        &parser_data.nodes, 
        &parser_data.scopes, 
        &parser_data.func_nodes,
        &parser_data.struct_nodes
    );
    if (r == -1) {
        del_str_table();
        del_parser(&parser_data);
        return -1;
    }
    if (gen_ssa_ir(&ir) == -1) {
        del_str_table();
        del_IR(&ir);
        del_parser(&parser_data);
        return -1;
    }
    print_ir(&ir.ssa);
    struct AsmGen asmgen;
    if (init_asmgen(&asmgen, X86_64) == -1) {
        del_str_table();
        del_IR(&ir);
        del_parser(&parser_data);
        return -1;
    }
    // `.globl`はアセンブリコードにだけ必要
    if ((emit_kind == EK_AsmCode && convert_global_def_asmcode(&asmgen, &ir.ssa) == -1) ||
        convert_ssa_to_asmcode(&asmgen, &ir.ssa, emit_kind) == -1 ||
        write_asm_code(&asmgen, emit_kind) != 0) {
        del_asmgen(&asmgen);
        del_str_table();
        del_IR(&ir);
        del_parser(&parser_data);
        return -1;
    }

    // メモリを解放
    del_str_table();
    del_IR(&ir);
    del_asmgen(&asmgen);
    del_parser(&parser_data);
    return 0;
}

// 1ファイル分の出力
struct Unit {
    struct IR ir;
    char* asm_code;
    size_t asm_len;
};

// `name`の関数を生成したファイル。なければ -1
static int defining_unit(const struct Unit* units, const int len, const NodeIdx name) {
    for (int u = 0; u < len; u++) {
        const struct Instructions* ir = &units[u].ir.ssa;
        for (uint32_t i = 0; i < ir->ir_len; i++) {
            if (ir->kinds[i] == IRK_Label && ir->types[i] == IRT_FUNC &&
                strcmp(str_table_get(ir->left_idx[i]), str_table_get(name)) == 0) {
                return u;
            }
        }
    }
    return -1;
}

// 他のファイルから呼ばれる関数を、定義した側で公開する
static int export_called(struct Unit* units, const int len) {
    for (int u = 0; u < len; u++) {
        const struct Instructions* ir = &units[u].ir.ssa;
        for (uint32_t i = 0; i < ir->ir_len; i++) {
            if (ir->kinds[i] != IRK_Call) {
                continue;
            }
            const int owner = defining_unit(units, len, ir->left_idx[i]);
            if (owner < 0) {
                diag_error_at(ir->spans[i], "呼び出す関数がありません: %s", str_table_get(ir->left_idx[i]));
                return -1;
            }
            if (owner != u && push_global_def(&units[owner].ir.ssa, ir->left_idx[i]) != 0) {
                return -1;
            }
        }
    }
    return 0;
}

// `ld`でそのままリンクできるように、`_start`は`exit`するコードにする
static const char start_stub[] =
    ".globl _start\n"
    "_start:\n"
    "    call " HEXL_START "\n"
    "    movl %eax, %edi\n"
    "    movl $60, %eax\n"
    "    syscall\n";

static int emit_unit(struct Unit* unit, const int has_start) {
    struct AsmGen gen;
    if (init_asmgen(&gen, X86_64) != 0) {
        return -1;
    }
    int r = convert_global_def_asmcode(&gen, &unit->ir.ssa);
    if (r == 0) {
        r = convert_ssa_to_asmcode(&gen, &unit->ir.ssa, EK_AsmCode);
    }
    if (r == 0 && has_start) {
        r = push_asmcode_to_heap(&gen, start_stub, sizeof(start_stub) - 1);
    }
    if (r == 0) {
        unit->asm_len = gen.asm_code_len;
        unit->asm_code = strdup(gen.asm_code);
        r = unit->asm_code == NULL ? -1 : 0;
    }
    del_asmgen(&gen);
    return r;
}

static int write_object(const char* path, const char* src, const size_t len) {
    struct Assembler as;
    if (as_init(&as, path) != 0) {
        return -1;
    }
    const int r = as_scan(src, len, as_statement, &as) == 0 &&
        as_link(&as) == 0 && as_write_object(&as, path) == 0 ? 0 : -1;
    as_del(&as);
    return r;
}

// `math__vec__` -> `math__vec.o`。起点のファイルは`main.hexl` -> `main.o`
static void object_name(const struct Module* module, char* out, const size_t cap) {
    if (module->prefix[0] != '\0') {
        snprintf(out, cap, "%.*s.o", (int)strlen(module->prefix) - 2, module->prefix);
        return;
    }
    const char* base = strrchr(module->path, '/');
    base = base == NULL ? module->path : base + 1;
    const char* dot = strrchr(base, '.');
    snprintf(out, cap, "%.*s.o", (int)(dot == NULL ? strlen(base) : (size_t)(dot - base)), base);
}

// ファイルごとにオブジェクトファイルを出力する。リンクはしない
static int build_objects(const struct Program* program) {
    struct Parser parser_data = {0};
    if (init_parser(&parser_data, program->tkns, program->tkns_len) != 0) {
        return -1;
    }
    struct Unit* units = calloc((size_t)program->modules_len, sizeof(*units));
    uint32_t func_end[MODULE_MAX];
    if (units == NULL) {
        return -1;
    }
    // 呼び出す側は相手の型が必要なので、全ファイルをパースしてから生成する
    diag_use_tokens(program->spans, &parser_data.idx, &parser_data.tkns_len);
    for (int m = 0; m < program->modules_len; m++) {
        parser_data.idx = program->modules[m].tkn_start;
        parser_data.tkns_len = program->modules[m].tkn_end;
        parser(&parser_data);
        func_end[m] = parser_data.func_nodes.node_len;
    }
    diag_end_tokens();

    // 具体化したものはファイルをまたいで共有し、最初に使ったファイルで生成する
    struct Instance* instances = NULL;
    int instance_len = 0;
    int instance_cap = 0;
    for (int m = 0; m < program->modules_len; m++) {
        struct IR* ir = &units[m].ir;
        if (init_IR(ir, &parser_data.nodes, &parser_data.scopes,
                &parser_data.func_nodes, &parser_data.struct_nodes) != 0) {
            return -1;
        }
        ir->func_begin = m == 0 ? 0 : func_end[m - 1];
        ir->func_end = func_end[m];
        ir->instances = instances;
        ir->instance_len = ir->instance_done = instance_len;
        ir->instance_cap = instance_cap;
        if (gen_ssa_ir(ir) != 0) {
            return -1;
        }
        instances = ir->instances;
        instance_len = ir->instance_len;
        instance_cap = ir->instance_cap;
    }

    if (export_called(units, program->modules_len) != 0) {
        return -1;
    }
    for (int m = 0; m < program->modules_len; m++) {
        // 起点のファイルは最後に並ぶ
        const int has_start = m == program->modules_len - 1 &&
            defining_unit(&units[m], 1, (NodeIdx)push_str_table(HEXL_START, strlen(HEXL_START))) == 0;
        if (emit_unit(&units[m], has_start) != 0) {
            return -1;
        }
    }

    for (int m = 0; m < program->modules_len; m++) {
        del_IR_unit(&units[m].ir);
    }
    free(instances);
    del_nodes(&parser_data.nodes);
    del_scopes(&parser_data.scopes);
    del_func_nodes(&parser_data.func_nodes);
    del_struct_def_node(&parser_data.struct_nodes);
    del_parser(&parser_data);
    // アセンブラは文字列テーブルを作り直すので、最後にまとめて変換する
    del_str_table();

    int result = 0;
    for (int m = 0; m < program->modules_len; m++) {
        char path[300];
        object_name(&program->modules[m], path, sizeof(path));
        if (result == 0) {
            result = write_object(path, units[m].asm_code, units[m].asm_len);
            if (result == 0) {
                printf("出力: %s\n", path);
            }
        }
        free(units[m].asm_code);
    }
    free(units);
    return result;
}

// 引数なしなら`a.s`、`--obj`か`use`があればオブジェクトファイル、`--elf`なら実行ファイル`a.out`を出力する
int main(int argc, char** argv) {
    enum EmitCodeKind emit_kind = EK_AsmCode;
    if (argc == 1) {
        LOG_ERR("command not found");
        return 0;
    }

    const char* file_name = argv[1];
    
    if (argc >= 2 && ends_with(file_name, ".hexl")) {
        if (argc >= 3 && strcmp(argv[2], "--elf") == 0) {
            emit_kind = EK_ByteCodeElfX64;
        }

        const int want_obj = argc >= 3 && strcmp(argv[2], "--obj") == 0;
        struct Program program;
        if (load_program(&program, file_name, want_obj) != 0) {
            del_str_table();
            return 1;
        }
        if (want_obj || program.has_use) {
            if (emit_kind == EK_ByteCodeElfX64) {
                fprintf(stderr, "error: `use`があるときは`--elf`は使えません(`.o`を出力します)\n");
                del_program(&program);
        del_str_table();
                return 1;
            }
            const int rc = build_objects(&program);
            del_program(&program);
            return rc == 0 ? 0 : 1;
        }
        const int rc = run(&program, emit_kind);
        del_program(&program);
        return rc == 0 ? 0 : 1;
    }
    else if (ends_with(file_name, ".s")) {
        assemble_api(file_name);
    } else {
        LOG_ERR("undef");
    }
    // if (argc == 2 && strcmp(argv[1], "--elf") == 0) {
    //     emit_kind = EK_ByteCodeElfX64;
    // } else if (argc != 1) {
    //     fprintf(stderr, "usage: %s [--elf]\n", argv[0]);
    //     return 1;
    // }
    return 0;
}