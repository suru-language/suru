#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "suru/lexer.h"
#include "suru/parser.h"
#include "suru/ast.h"
#include "suru/semantic.h"
#include "suru/ir.h"
#include "suru/optimizer.h"
#include "suru/backend.h"

#define SURU_VERSION "0.3.0-dev"

#ifndef SURU_RUNTIME_ARCHIVE
#define SURU_RUNTIME_ARCHIVE "runtime/libsuru-runtime.a"
#endif

static int cmd_tokens(const char *path) {
    Lexer *l = lexer_open(path);
    if (!l) {
        fprintf(stderr, "suru: cannot open '%s'\n", path);
        return 1;
    }
    Token t;
    int failed = 0;
    for (;;) {
        t = lexer_next(l);
        if (t.type == TOK_ERROR) {
            const char *err = lexer_error(l);
            fprintf(stderr, "%s:%d:%d: error: %s\n",
                    path, t.line, t.column, err ? err : "lexical error");
            failed = 1;
            break;
        }
        printf("%d:%d %s", t.line, t.column, token_type_to_string(t.type));
        if (t.type == TOK_INT) printf(" %ld", t.value.int_val);
        else if (t.type == TOK_IDENT || t.type == TOK_TEXT)
            printf(" '%s'", t.value.str_val);
        printf("\n");
        token_free(&t);
        if (t.type == TOK_EOF) break;
    }
    lexer_close(l);
    return failed;
}

/* Parse, analyze, lower to IR, verify, and optionally dump.
 * Exit 0 = OK, 1 = error. */
static int build_pipeline(const char *path, int dump_ir, int opt_level) {
    Parser *p = parser_open(path);
    if (!p) {
        fprintf(stderr, "suru: cannot open '%s'\n", path);
        return 1;
    }
    AstNode *program = parser_parse_program(p);
    if (!program) {
        fprintf(stderr, "%s:%d:%d: error: %s\n",
                path, parser_error_line(p), parser_error_column(p),
                parser_error(p));
        parser_close(p);
        return 1;
    }
    parser_close(p);

    SemAnalyzer *sa = sem_new(path);
    if (!sem_analyze(sa, program)) {
        for (int i = 0; i < sem_error_count(sa); i++) {
            fprintf(stderr, "%s\n", sem_error(sa, i));
        }
        sem_free(sa);
        ast_free(program);
        return 1;
    }
    sem_free(sa);

    IrModule *ir = ir_lower(program);
    if (ir) ir_set_source_file(ir, path);
    if (!ir) {
        fprintf(stderr, "%s: error: IR lowering failed\n", path);
        ast_free(program);
        return 1;
    }
    char *verr = NULL;
    if (getenv("SURU_IR_DEBUG")) ir_dump(ir);
    if (!ir_verify(ir, &verr)) {
        fprintf(stderr, "%s: IR verification failed: %s\n",
                path, verr ? verr : "unknown error");
        free(verr);
        ir_free(ir);
        ast_free(program);
        return 1;
    }

    char *oerr = NULL;
    if (!optimizer_run(ir, opt_level, &oerr)) {
        fprintf(stderr, "%s: optimizer error: %s\n",
                path, oerr ? oerr : "unknown");
        free(oerr);
        ir_free(ir);
        ast_free(program);
        return 1;
    }
    free(oerr);

    /* Re-verify after optimization: passes must preserve validity. */
    if (!ir_verify(ir, &verr)) {
        fprintf(stderr, "%s: IR verification failed after optimization: %s\n",
                path, verr ? verr : "unknown error");
        free(verr);
        ir_free(ir);
        ast_free(program);
        return 1;
    }
    free(verr);

    if (dump_ir) ir_dump(ir);

    ir_free(ir);
    ast_free(program);
    return 0;
}

/* Parse + analyze only (no IR). */
static int cmd_check(const char *path) {
    Parser *p = parser_open(path);
    if (!p) {
        fprintf(stderr, "suru: cannot open '%s'\n", path);
        return 1;
    }
    AstNode *program = parser_parse_program(p);
    if (!program) {
        fprintf(stderr, "%s:%d:%d: error: %s\n",
                path, parser_error_line(p), parser_error_column(p),
                parser_error(p));
        parser_close(p);
        return 1;
    }
    parser_close(p);

    SemAnalyzer *sa = sem_new(path);
    int valid = sem_analyze(sa, program);
    for (int i = 0; i < sem_error_count(sa); i++) {
        fprintf(stderr, "%s\n", sem_error(sa, i));
    }
    sem_free(sa);
    ast_free(program);
    return valid ? 0 : 1;
}

/* Compile: front end -> IR -> object -> native executable.
 * Output executable path: derived from source (dir/<base>) unless -o given. */
static int cmd_build(const char *path, const char *out_override, int opt_level) {
    /* 1. front end through verified IR */
    Parser *p = parser_open(path);
    if (!p) {
        fprintf(stderr, "suru: cannot open '%s'\n", path);
        return 1;
    }
    AstNode *program = parser_parse_program(p);
    if (!program) {
        fprintf(stderr, "%s:%d:%d: error: %s\n",
                path, parser_error_line(p), parser_error_column(p),
                parser_error(p));
        parser_close(p);
        return 1;
    }
    parser_close(p);

    SemAnalyzer *sa = sem_new(path);
    if (!sem_analyze(sa, program)) {
        for (int i = 0; i < sem_error_count(sa); i++) {
            fprintf(stderr, "%s\n", sem_error(sa, i));
        }
        sem_free(sa);
        ast_free(program);
        return 1;
    }
    sem_free(sa);

    IrModule *ir = ir_lower(program);
    if (ir) ir_set_source_file(ir, path);
    if (!ir) {
        fprintf(stderr, "%s: error: IR lowering failed\n", path);
        ast_free(program);
        return 1;
    }
    char *verr = NULL;
    if (!ir_verify(ir, &verr)) {
        fprintf(stderr, "%s: IR verification failed: %s\n",
                path, verr ? verr : "unknown");
        free(verr);
        ir_free(ir);
        ast_free(program);
        return 1;
    }
    free(verr);

    char *oerr = NULL;
    if (!optimizer_run(ir, opt_level, &oerr)) {
        fprintf(stderr, "%s: optimizer error: %s\n",
                path, oerr ? oerr : "unknown");
        free(oerr);
        ir_free(ir);
        ast_free(program);
        return 1;
    }
    free(oerr);
    if (!ir_verify(ir, &verr)) {
        fprintf(stderr, "%s: IR verification failed after optimization: %s\n",
                path, verr ? verr : "unknown");
        free(verr);
        ir_free(ir);
        ast_free(program);
        return 1;
    }
    free(verr);

    /* 2. derive the executable output path */
    char out_exe[1024];
    if (out_override) {
        snprintf(out_exe, sizeof(out_exe), "%s", out_override);
    } else {
        const char *slash = strrchr(path, '/');
        char basebuf[512];
        const char *base = slash ? slash + 1 : path;
        snprintf(basebuf, sizeof(basebuf), "%s", base);
        char *dot = strrchr(basebuf, '.');
        if (dot) *dot = '\0';
        if (slash) {
            snprintf(out_exe, sizeof(out_exe), "%.*s%s",
                     (int)(slash - path + 1), path, basebuf);
        } else {
            snprintf(out_exe, sizeof(out_exe), "%s", basebuf);
        }
    }

    char obj_path[1100];
    snprintf(obj_path, sizeof(obj_path), "%s.suru.o", out_exe);

    char berr[512];
    if (backend_emit_object(ir, obj_path, berr, sizeof(berr)) != 0) {
        fprintf(stderr, "%s: backend error: %s\n", path, berr);
        ir_free(ir);
        ast_free(program);
        return 1;
    }
    ir_free(ir);
    ast_free(program);

    /* 3. find the runtime archive and link */
    const char *rt = SURU_RUNTIME_ARCHIVE;
    FILE *rt_check = fopen(rt, "r");
    if (!rt_check) {
        fprintf(stderr, "suru: runtime archive not found at '%s'\n", rt);
        return 1;
    }
    fclose(rt_check);

    char cmd[4096];
    snprintf(cmd, sizeof(cmd), "cc \"%s\" \"%s\" -o \"%s\"",
             obj_path, rt, out_exe);
    fflush(stdout);
    int rc = system(cmd);
    if (rc != 0) {
        fprintf(stderr, "suru: linking failed (exit %d)\n", rc);
        return 1;
    }
    remove(obj_path); /* clean intermediate */

    printf("%s\n", out_exe);
    return 0;
}

/* Build then execute the produced binary. */
static int cmd_run(const char *path, int opt_level) {
    /* Reuse the build logic by capturing its output path. */
    /* For simplicity, re-derive the path the same way cmd_build does. */
    char out_exe[1024];
    const char *slash = strrchr(path, '/');
    char basebuf[512];
    const char *base = slash ? slash + 1 : path;
    snprintf(basebuf, sizeof(basebuf), "%s", base);
    char *dot = strrchr(basebuf, '.');
    if (dot) *dot = '\0';
    if (slash) {
        snprintf(out_exe, sizeof(out_exe), "%.*s%s",
                 (int)(slash - path + 1), path, basebuf);
    } else {
        snprintf(out_exe, sizeof(out_exe), "%s", basebuf);
    }
    (void)remove(out_exe); /* force rebuild */

    int rc = cmd_build(path, NULL, opt_level);
    if (rc != 0) return rc;
    /* Relative paths without a directory component need a ./ prefix for
     * the shell to execute them. */
    char run_cmd[1150];
    if (strchr(out_exe, '/')) {
        snprintf(run_cmd, sizeof(run_cmd), "%s", out_exe);
    } else {
        snprintf(run_cmd, sizeof(run_cmd), "./%s", out_exe);
    }
    fflush(stdout);
    int r = system(run_cmd);
    return (r == 0) ? 0 : 1;
}

static void usage(FILE *out) {
    fprintf(out,
        "suru %s - the SURU language compiler\n"
        "\n"
        "Usage:\n"
        "  suru version                      Print the compiler version\n"
        "  suru tokens <file>                Tokenize a file (debug)\n"
        "  suru check <file>                 Parse and validate\n"
        "  suru ir <file> [--optimized]      Lower to IR and dump (debug)\n"
        "  suru build <file> [-o out] [-O0|-O1]  Compile to a native executable\n"
        "  suru run <file> [-O0|-O1]         Build and run\n"
        "\n"
        "Optimization: -O0 (default, no optional passes), -O1 (conservative\n"
        "passes). The default is -O0.\n",
        SURU_VERSION);
}

/* Parse an optimization flag; returns level or -1 if not an -O flag. */
static int parse_opt_flag(const char *arg) {
    if (strcmp(arg, "-O0") == 0) return 0;
    if (strcmp(arg, "-O1") == 0) return 1;
    return -1;
}

int main(int argc, char **argv) {
    if (argc < 2) {
        usage(stderr);
        return 2;
    }
    if (strcmp(argv[1], "version") == 0) {
        printf("suru %s\n", SURU_VERSION);
        return 0;
    }
    if (strcmp(argv[1], "tokens") == 0) {
        if (argc != 3) { usage(stderr); return 2; }
        return cmd_tokens(argv[2]);
    }
    if (strcmp(argv[1], "check") == 0) {
        if (argc != 3) { usage(stderr); return 2; }
        return cmd_check(argv[2]);
    }
    if (strcmp(argv[1], "ir") == 0) {
        if (argc != 3 && argc != 4) { usage(stderr); return 2; }
        int opt = 0;
        if (argc == 4) {
            if (strcmp(argv[3], "--optimized") == 0) {
                opt = 1;
            } else {
                fprintf(stderr, "suru: unknown option '%s' for 'ir'\n", argv[3]);
                return 2;
            }
        }
        return build_pipeline(argv[2], 1, opt);
    }
    if (strcmp(argv[1], "build") == 0) {
        /* Grammar: build <file> [-o <out>] [-O0|-O1] in any order after file. */
        if (argc < 3) { usage(stderr); return 2; }
        const char *out = NULL;
        int opt = 0;
        for (int i = 3; i < argc; i++) {
            int lvl = parse_opt_flag(argv[i]);
            if (lvl >= 0) { opt = lvl; continue; }
            if (strcmp(argv[i], "-o") == 0 && i + 1 < argc) {
                out = argv[++i];
                continue;
            }
            fprintf(stderr, "suru: invalid build option '%s'\n", argv[i]);
            return 2;
        }
        return cmd_build(argv[2], out, opt);
    }
    if (strcmp(argv[1], "run") == 0) {
        if (argc < 3) { usage(stderr); return 2; }
        int opt = 0;
        for (int i = 3; i < argc; i++) {
            int lvl = parse_opt_flag(argv[i]);
            if (lvl >= 0) { opt = lvl; continue; }
            fprintf(stderr, "suru: invalid run option '%s'\n", argv[i]);
            return 2;
        }
        return cmd_run(argv[2], opt);
    }
    fprintf(stderr, "suru: unknown command '%s'\n", argv[1]);
    usage(stderr);
    return 2;
}