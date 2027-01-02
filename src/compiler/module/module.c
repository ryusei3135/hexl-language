/*
*  `use`の解決
*
*  1. 起点のファイルから`use`をたどって、全ファイルを字句解析する
*  2. 各ファイルのトップレベルの定義を集める
*  3. 定義の名前にファイルごとの接頭辞を付け、`alias::name`を1つの名前に置き換える
*/

#include <limits.h>
#include <unistd.h>

#include "module.h"
#include "../lex/lex.h"


#define MAX_USES 64
#define MAX_SEGMENTS 16
#define NONE (-1)

struct Def {
    int name_idx;
    int is_struct;
    int is_generic;
};

struct Use {
    // `_`なら NONE
    int alias_idx;
    int segments[MAX_SEGMENTS];
    int segments_len;
    int target;
    struct Span span;
};

struct Source {
    char* path;
    char prefix[256];
    // `use`の文を除いたトークン
    struct Tkn* tkns;
    struct Span* spans;
    size_t len;
    struct Def* defs;
    int defs_len;
    struct Use uses[MAX_USES];
    int uses_len;
};

struct Loader {
    struct Source* sources[MODULE_MAX];
    int len;
    // 読み終わった順 (使われる側が先)
    int order[MODULE_MAX];
    int order_len;
    char root_dir[PATH_MAX];
    int has_use;
};


static int is_word(const int idx, const char* word) {
    return idx >= 0 && strcmp(str_table_get((NodeIdx)idx), word) == 0;
}

static int same_name(const int a, const int b) {
    return strcmp(str_table_get((NodeIdx)a), str_table_get((NodeIdx)b)) == 0;
}

static int kind_is(const struct Tkn* t, const size_t len, const size_t i, const enum TknKind kind) {
    return i < len && t[i].kind == kind;
}

static char* read_source(const char* path, size_t* len) {
    FILE* fp = fopen(path, "rb");
    if (fp == NULL) {
        perror(path);
        return NULL;
    }
    char* buf = NULL;
    long size;
    if (fseek(fp, 0, SEEK_END) == 0 && (size = ftell(fp)) >= 0 && fseek(fp, 0, SEEK_SET) == 0 &&
        (buf = (char*)malloc((size_t)size + 1)) != NULL &&
        fread(buf, 1, (size_t)size, fp) == (size_t)size) {
        buf[size] = '\0';
        *len = (size_t)size;
    } else {
        fprintf(stderr, "%s: 読み込みに失敗しました\n", path);
        free(buf);
        buf = NULL;
    }
    fclose(fp);
    return buf;
}

// 標準ライブラリの場所。環境変数`HEXL_STD`か、コンパイラと同じ場所の`std`
static int std_dir(char out[PATH_MAX]) {
    const char* env = getenv("HEXL_STD");
    if (env != NULL) {
        return snprintf(out, PATH_MAX, "%s", env) < PATH_MAX ? 0 : -1;
    }
    char exe[PATH_MAX];
    const ssize_t n = readlink("/proc/self/exe", exe, sizeof(exe) - 1);
    if (n < 0) {
        return -1;
    }
    exe[n] = '\0';
    char* slash = strrchr(exe, '/');
    if (slash == NULL) {
        return -1;
    }
    *slash = '\0';
    return snprintf(out, PATH_MAX, "%s/std", exe) < PATH_MAX ? 0 : -1;
}

static int load_file(struct Loader* loader, const char* path, const char* prefix);

// `use`の先のファイルを読んで、`sources`の番号を返す
// `from_std`は`use`を書いたファイルが標準ライブラリなら1
static int load_use(struct Loader* loader, const struct Use* use, const int from_std) {
    char path[PATH_MAX];
    char prefix[256] = "";
    size_t path_len = 0;
    size_t prefix_len = 0;
    int first = 0;
    const int names_std = is_word(use->segments[0], "std");
    // 標準ライブラリの中の`use`は、利用者のファイルではなく`std`の中を指す
    if (names_std || from_std) {
        if (names_std && use->segments_len < 2) {
            diag_error_at(use->span, "`use.std`の後にはファイル名が必要です");
            return -1;
        }
        if (std_dir(path) == -1) {
            diag_error_at(use->span, "標準ライブラリの場所が分かりません");
            return -1;
        }
        prefix_len = (size_t)snprintf(prefix, sizeof(prefix), "std__");
        first = names_std;
    } else {
        snprintf(path, sizeof(path), "%s", loader->root_dir);
    }
    path_len = strlen(path);
    for (int i = first; i < use->segments_len; i++) {
        const char* segment = str_table_get((NodeIdx)use->segments[i]);
        path_len += (size_t)snprintf(path + path_len, sizeof(path) - path_len, "/%s", segment);
        prefix_len += (size_t)snprintf(prefix + prefix_len, sizeof(prefix) - prefix_len, "%s__", segment);
        if (path_len >= sizeof(path) || prefix_len >= sizeof(prefix)) {
            diag_error_at(use->span, "`use`のパスが長すぎます");
            return -1;
        }
    }
    if (path_len + 6 > sizeof(path)) {
        diag_error_at(use->span, "`use`のパスが長すぎます");
        return -1;
    }
    strcpy(path + path_len, ".hexl");

    char real[PATH_MAX];
    if (realpath(path, real) == NULL) {
        diag_error_at(use->span, "`use`するファイルがありません: %s", path);
        return -1;
    }
    for (int i = 0; i < loader->len; i++) {
        if (strcmp(loader->sources[i]->path, real) == 0) {
            return i;
        }
    }
    return load_file(loader, real, prefix);
}

// `ident: use.a b` を読み、文の後ろの位置を返す。失敗は0
static size_t read_use(const struct Tkn* t, const size_t len, const size_t start, struct Use* use) {
    use->alias_idx = is_word(t[start].val_idx, "_") ? NONE : t[start].val_idx;
    use->segments_len = 0;
    size_t i = start + 3;
    for (;;) {
        if (kind_is(t, len, i, TK_Dot)) {
            if (!kind_is(t, len, i + 1, TK_Ident)) {
                return 0;
            }
            i++;
        } else if (!(kind_is(t, len, i, TK_Ident) && !t[i].newline_before &&
                !kind_is(t, len, i + 1, TK_Colon))) {
            break;
        }
        if (use->segments_len >= MAX_SEGMENTS) {
            return 0;
        }
        use->segments[use->segments_len++] = t[i++].val_idx;
    }
    return use->segments_len > 0 ? i : 0;
}

// 深さ0の`name:`がトップレベルの定義
static int collect_defs(struct Source* source) {
    const struct Tkn* t = source->tkns;
    const size_t len = source->len;
    int depth = 0;
    for (size_t i = 0; i < len; i++) {
        if (t[i].kind == TK_LBrace || t[i].kind == TK_LParen) {
            depth++;
        } else if (t[i].kind == TK_RBrace || t[i].kind == TK_RParen) {
            depth--;
        }
        if (depth != 0 || t[i].kind != TK_Ident || !kind_is(t, len, i + 1, TK_Colon) ||
            (i > 0 && t[i - 1].kind == TK_Colon) || is_word(t[i].val_idx, "inline") ||
            is_word(t[i].val_idx, "mut") || is_word(t[i].val_idx, "pub")) {
            continue;
        }
        struct Def def = {.name_idx = t[i].val_idx};
        size_t k = i + 2;
        // `name:pub:inline:<T>` の`pub:` `inline:`
        while (kind_is(t, len, k, TK_Ident) && kind_is(t, len, k + 1, TK_Colon) &&
            (is_word(t[k].val_idx, "pub") || is_word(t[k].val_idx, "inline"))) {
            k += 2;
        }
        if (kind_is(t, len, k, TK_LAngleBracket)) {
            def.is_generic = 1;
            while (k < len && t[k].kind != TK_RAngleBracket) {
                k++;
            }
            k++;
        }
        def.is_struct = kind_is(t, len, k, TK_Ident) && is_word(t[k].val_idx, "struct") &&
            kind_is(t, len, k + 1, TK_LBrace);

        struct Def* tmp = realloc(source->defs, sizeof(*tmp) * (size_t)(source->defs_len + 1));
        if (tmp == NULL) {
            return -1;
        }
        source->defs = tmp;
        source->defs[source->defs_len++] = def;
    }
    return 0;
}

static int load_file(struct Loader* loader, const char* path, const char* prefix) {
    if (loader->len >= MODULE_MAX) {
        fprintf(stderr, "%s: error: `use`するファイルが多すぎます\n", path);
        return -1;
    }
    struct Source* source = calloc(1, sizeof(*source));
    if (source == NULL || (source->path = strdup(path)) == NULL) {
        free(source);
        return -1;
    }
    snprintf(source->prefix, sizeof(source->prefix), "%s", prefix);
    const int id = loader->len;
    loader->sources[loader->len++] = source;

    size_t src_len;
    char* src = read_source(path, &src_len);
    if (src == NULL) {
        return -1;
    }
    const int file = diag_add_file(path, src, src_len);
    if (file < 0) {
        free(src);
        return -1;
    }
    lexer_file(file);
    if (lexer(src, src_len) == -1) {
        free(src);
        return -1;
    }
    free(src);

    // 次のファイルを読むと`lexer`の結果は消えるので、先にコピーする
    const struct Tkn* t = lex_tkns();
    const size_t len = (size_t)lex_tkns_len();
    source->tkns = malloc(sizeof(*source->tkns) * (len + 1));
    source->spans = malloc(sizeof(*source->spans) * (len + 1));
    const struct Span* spans = lex_spans();
    if (source->tkns == NULL || source->spans == NULL) {
        return -1;
    }
    int depth = 0;
    for (size_t i = 0; i < len;) {
        if (depth == 0 && t[i].kind == TK_Ident && kind_is(t, len, i + 1, TK_Colon) &&
            kind_is(t, len, i + 2, TK_Ident) && is_word(t[i + 2].val_idx, "use")) {
            if (source->uses_len >= MAX_USES) {
                fprintf(stderr, "%s: error: `use`が多すぎます\n", path);
                return -1;
            }
            struct Use* use = &source->uses[source->uses_len];
            use->span = spans[i];
            const size_t next = read_use(t, len, i, use);
            if (next == 0) {
                diag_error_at(spans[i], "`use`の書き方が違います(`name: use.path file`)");
                return -1;
            }
            for (int u = 0; u < source->uses_len; u++) {
                if (use->alias_idx != NONE && source->uses[u].alias_idx != NONE &&
                    same_name(use->alias_idx, source->uses[u].alias_idx)) {
                    diag_error_at(spans[i], "`use`の名前が重複しています: %s",
                        str_table_get((NodeIdx)use->alias_idx));
                    return -1;
                }
            }
            use->span.end = spans[next - 1].end;
            source->uses_len++;
            i = next;
            continue;
        }
        if (t[i].kind == TK_LBrace || t[i].kind == TK_LParen) {
            depth++;
        } else if (t[i].kind == TK_RBrace || t[i].kind == TK_RParen) {
            depth--;
        }
        source->spans[source->len] = spans[i];
        source->tkns[source->len++] = t[i++];
    }
    if (collect_defs(source) == -1) {
        return -1;
    }

    // 生成し終わっていないファイルを指す`use`(循環)は、読み込み済みとして扱う
    for (int u = 0; u < source->uses_len; u++) {
        loader->has_use = 1;
        source->uses[u].target = load_use(loader, &source->uses[u],
            strncmp(source->prefix, "std__", 5) == 0);
        if (source->uses[u].target < 0) {
            return -1;
        }
    }
    loader->order[loader->order_len++] = id;
    return id;
}

static const struct Def* find_def(const struct Source* source, const int name_idx) {
    for (int i = 0; i < source->defs_len; i++) {
        if (same_name(source->defs[i].name_idx, name_idx)) {
            return &source->defs[i];
        }
    }
    return NULL;
}

static int join_name(const char* prefix, const int name_idx) {
    char name[512];
    const int len = snprintf(name, sizeof(name), "%s%s", prefix, str_table_get((NodeIdx)name_idx));
    return len < 0 || len >= (int)sizeof(name) ? -1 : push_str_table(name, (uint32_t)len);
}

// `t[i]`から`use`で指定した名前`a::b::`が始まっていれば、その後ろの位置。違えば0
static size_t match_use(const struct Use* use, const struct Tkn* t, const size_t len, size_t i) {
    const int parts = use->alias_idx != NONE ? 1 : use->segments_len;
    for (int p = 0; p < parts; p++) {
        const int want = use->alias_idx != NONE ? use->alias_idx : use->segments[p];
        if (!kind_is(t, len, i, TK_Ident) || !same_name(t[i].val_idx, want) ||
            !kind_is(t, len, i + 1, TK_ColonColon)) {
            return 0;
        }
        i += 2;
    }
    return i;
}

// `t[i]`がフィールド名やメソッド名でなく、トップレベルの定義を指す位置なら1
static int refers_def(const struct Def* def, const struct Tkn* t, const size_t len,
    const size_t i, const int depth) {
    if (i > 0 && (t[i - 1].kind == TK_Dot || t[i - 1].kind == TK_ColonColon)) {
        return 0;
    }
    // 連結呼び出しの`}: elif(..)`。`}: S|S::end`のような型の指定は除く
    if (!def->is_struct && i > 1 && t[i - 1].kind == TK_Colon && t[i - 2].kind == TK_RBrace) {
        return 0;
    }
    if (depth == 0 && kind_is(t, len, i + 1, TK_Colon)) {
        return 1;
    }
    if (def->is_struct) {
        return !kind_is(t, len, i + 1, TK_Colon);
    }
    return kind_is(t, len, i + 1, TK_LParen) ||
        (def->is_generic && kind_is(t, len, i + 1, TK_LAngleBracket));
}

// 起点のファイルの名前を、`use`せずに使っていれば1
static int leaks_root(const struct Def* def, const struct Tkn* t, const size_t len, const size_t i) {
    if (def->is_struct) {
        return kind_is(t, len, i + 1, TK_ColonColon) || kind_is(t, len, i + 1, TK_LBrace) ||
            (i > 0 && t[i - 1].kind == TK_Colon);
    }
    return kind_is(t, len, i + 1, TK_LParen) && !(i > 0 && t[i - 1].kind == TK_Dot);
}

// `source`のトークンの名前を置き換えて`out`に足す
static int rewrite(const struct Loader* loader, const struct Source* source,
    const int object_mode, struct Tkn* out, struct Span* out_spans, size_t* out_len) {
    const struct Tkn* t = source->tkns;
    const size_t len = source->len;
    const struct Source* root = loader->sources[0];
    int depth = 0;

    for (int u = 0; u < source->uses_len; u++) {
        const int alias = source->uses[u].alias_idx;
        if (alias != NONE && find_def(source, alias) != NULL) {
            diag_error_at(source->uses[u].span, "`use`の名前が定義と重複しています: %s",
                str_table_get((NodeIdx)alias));
            return -1;
        }
    }

    for (size_t i = 0; i < len; i++) {
        struct Tkn tkn = t[i];
        if (tkn.kind == TK_LBrace || tkn.kind == TK_LParen) {
            depth++;
        } else if (tkn.kind == TK_RBrace || tkn.kind == TK_RParen) {
            depth--;
        }
        struct Span span = source->spans[i];
        if (tkn.kind != TK_Ident) {
            out_spans[*out_len] = span;
            out[(*out_len)++] = tkn;
            continue;
        }

        // `alias::name` か `path::name`
        const struct Use* use = NULL;
        size_t member = 0;
        if (i == 0 || (t[i - 1].kind != TK_Dot && t[i - 1].kind != TK_ColonColon)) {
            for (int u = 0; u < source->uses_len; u++) {
                const size_t end = match_use(&source->uses[u], t, len, i);
                if (end > member) {
                    member = end;
                    use = &source->uses[u];
                }
            }
        }
        if (use != NULL) {
            const struct Source* target = loader->sources[use->target];
            if (!kind_is(t, len, member, TK_Ident)) {
                diag_error_at(source->spans[member - 1], "`::`の後には名前が必要です");
                return -1;
            }
            if (find_def(target, t[member].val_idx) == NULL) {
                diag_error_at(source->spans[member], "`%s`は %s にありません",
                    str_table_get((NodeIdx)t[member].val_idx), target->path);
                return -1;
            }
            // `_start`だけは別の名前にしているので、外からは呼べない
            if (is_word(t[member].val_idx, "_start")) {
                diag_error_at(source->spans[member], "`_start`は`use`して呼べません");
                return -1;
            }
            tkn.val_idx = join_name(target->prefix, t[member].val_idx);
            // `alias::name`全体の位置
            span.end = source->spans[member].end;
            i = member;
        } else {
            const struct Def* def = find_def(source, tkn.val_idx);
            if (def != NULL && refers_def(def, t, len, i, depth)) {
                if (is_word(tkn.val_idx, "_start")) {
                    if (source != root) {
                        diag_error_at(span, "`_start`は起点のファイルにだけ書けます");
                        return -1;
                    }
                    if (object_mode) {
                        tkn.val_idx = push_str_table(HEXL_START, (uint32_t)strlen(HEXL_START));
                    }
                } else if (source->prefix[0] != '\0') {
                    tkn.val_idx = join_name(source->prefix, tkn.val_idx);
                }
            } else if (def == NULL && source != root) {
                const struct Def* other = find_def(root, tkn.val_idx);
                if (other != NULL && leaks_root(other, t, len, i)) {
                    diag_error_at(span, "`use`していない名前です: %s",
                        str_table_get((NodeIdx)tkn.val_idx));
                    return -1;
                }
            }
        }
        if (tkn.val_idx < 0) {
            return -1;
        }
        out_spans[*out_len] = span;
        out[(*out_len)++] = tkn;
    }
    return 0;
}

int load_program(struct Program* program, const char* root_path, int object_mode) {
    memset(program, 0, sizeof(*program));
    struct Loader* loader = calloc(1, sizeof(*loader));
    if (loader == NULL) {
        return -1;
    }
    int result = -1;
    char real[PATH_MAX];
    if (realpath(root_path, real) == NULL) {
        perror(root_path);
        goto end;
    }
    // `use`のパスは起点のファイルがあるディレクトリから数える
    snprintf(loader->root_dir, sizeof(loader->root_dir), "%s", real);
    *strrchr(loader->root_dir, '/') = '\0';
    if (load_file(loader, real, "") < 0) {
        goto end;
    }
    program->has_use = loader->has_use;
    object_mode |= loader->has_use;

    size_t total = 0;
    for (int i = 0; i < loader->len; i++) {
        total += loader->sources[i]->len;
    }
    program->tkns = malloc(sizeof(*program->tkns) * (total + 1));
    program->spans = malloc(sizeof(*program->spans) * (total + 1));
    if (program->tkns == NULL || program->spans == NULL) {
        goto end;
    }
    for (int i = 0; i < loader->order_len; i++) {
        const struct Source* source = loader->sources[loader->order[i]];
        struct Module* module = &program->modules[program->modules_len++];
        module->path = strdup(source->path);
        snprintf(module->prefix, sizeof(module->prefix), "%s", source->prefix);
        module->tkn_start = program->tkns_len;
        if (module->path == NULL ||
            rewrite(loader, source, object_mode, program->tkns, program->spans, &program->tkns_len) == -1) {
            goto end;
        }
        module->tkn_end = program->tkns_len;
    }
    result = 0;

end:
    for (int i = 0; i < loader->len; i++) {
        free(loader->sources[i]->path);
        free(loader->sources[i]->tkns);
        free(loader->sources[i]->spans);
        free(loader->sources[i]->defs);
        free(loader->sources[i]);
    }
    free(loader);
    lex_del();
    if (result != 0) {
        del_program(program);
    }
    return result;
}

void del_program(struct Program* program) {
    for (int i = 0; i < program->modules_len; i++) {
        free(program->modules[i].path);
    }
    free(program->tkns);
    free(program->spans);
    memset(program, 0, sizeof(*program));
}
