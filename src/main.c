

#include "common.h"
#include "parse.h"
#include "compiler/lex/lex.h"
#include "parse.h"
#include "ir.h"
#include "asmgen.h"
#include "debug/debug.h"

#include <sys/stat.h>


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

static int run(const char* src, size_t len, const enum EmitCodeKind emit_kind) {
    if (lexer(src, len) == -1) {
        return -1;
    }
    const struct Tkn* t = lex_tkns();

    struct Parser parser_data = {0};
    if (init_parser(&parser_data, t, lex_tkns_len()) == -1) {
        lex_del();
        del_str_table();
        return -1;
    }

    parser(&parser_data);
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
        lex_del();
        del_str_table();
        del_parser(&parser_data);
        return -1;
    }
    if (gen_ssa_ir(&ir) == -1) {
        lex_del();
        del_str_table();
        del_IR(&ir);
        del_parser(&parser_data);
        return -1;
    }
    print_ir(&ir.ssa);
    struct AsmGen asmgen;
    if (init_asmgen(&asmgen, X86_64) == -1) {
        lex_del();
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
        lex_del();
        del_str_table();
        del_IR(&ir);
        del_parser(&parser_data);
        return -1;
    }

    // メモリを解放
    lex_del();
    del_str_table();
    del_IR(&ir);
    del_asmgen(&asmgen);
    del_parser(&parser_data);
    return 0;
}

// 引数なしなら`a.s`、`--elf`なら実行ファイル`a.out`を出力する
int main(int argc, char** argv) {
    enum EmitCodeKind emit_kind = EK_AsmCode;
    if (argc == 2 && strcmp(argv[1], "--elf") == 0) {
        emit_kind = EK_ByteCodeElfX64;
    } else if (argc != 1) {
        fprintf(stderr, "usage: %s [--elf]\n", argv[0]);
        return 1;
    }
    FILE* file = fopen("test.hexl", "rb");
    if (file == NULL) {
        perror("test.hexl");
        return 1;
    }

    if (fseek(file, 0, SEEK_END) != 0) {
        perror("test.hexl");
        fclose(file);
        return 1;
    }
    long file_size = ftell(file);
    if (file_size < 0) {
        perror("test.hexl");
        fclose(file);
        return 1;
    }
    if ((uintmax_t)file_size >= (uintmax_t)SIZE_MAX) {
        fprintf(stderr, "test.hexl: file is too large\n");
        fclose(file);
        return 1;
    }
    if (fseek(file, 0, SEEK_SET) != 0) {
        perror("test.hexl");
        fclose(file);
        return 1;
    }

    size_t len = (size_t)file_size;
    char* src = (char*)malloc(len + 1);
    if (src == NULL) {
        fprintf(stderr, "test.hexl: out of memory\n");
        fclose(file);
        return 1;
    }
    if (fread(src, 1, len, file) != len) {
        if (ferror(file)) {
            perror("test.hexl");
        } else {
            fprintf(stderr, "test.hexl: unexpected end of file\n");
        }
        free(src);
        fclose(file);
        return 1;
    }
    if (fclose(file) != 0) {
        perror("test.hexl");
        free(src);
        return 1;
    }

    src[len] = '\0';
    int rc = run(src, len, emit_kind);
    free(src);
    return rc == 0 ? 0 : 1;
}