#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "suru/lexer.h"
#include "suru/parser.h"
#include "suru/ast.h"
#include "suru/semantic.h"
#include "suru/modules.h"
#include "suru/ir.h"
#include "suru/sir.h"
#include "suru/optimizer.h"
#include "suru/backend.h"

#define SURU_VERSION "0.21.0"

#ifndef SURU_RUNTIME_ARCHIVE
#define SURU_RUNTIME_ARCHIVE "runtime/libsuru-runtime.a"
#endif

#ifndef SURU_RUNTIME_MIXED_ARCHIVE
#define SURU_RUNTIME_MIXED_ARCHIVE "runtime/libsuru-runtime-mixed.a"
#endif

#ifndef SURU_BOUNDED_RUNTIME_ARCHIVE
#define SURU_BOUNDED_RUNTIME_ARCHIVE "runtime/libsuru-bounded-runtime.a"
#endif

/* Resolve the runtime archive for linking.
 * Selection order (0.12 D5): explicit SURU_RUNTIME_ARCHIVE environment
 * override; else the mixed archive (SURU implementations + C bridge) when
 * present; else the compiled-in C-only reference archive. */
static const char *runtime_archive_path(void) {
    const char *env = getenv("SURU_RUNTIME_ARCHIVE");
    if (env && env[0]) return env;
    FILE *mixed = fopen(SURU_RUNTIME_MIXED_ARCHIVE, "r");
    if (mixed) {
        fclose(mixed);
        return SURU_RUNTIME_MIXED_ARCHIVE;
    }
    return SURU_RUNTIME_ARCHIVE;
}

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
    char *modules_error = NULL;
    AstNode *loaded = modules_load_program(path, &modules_error);
    if (!loaded) {
        fprintf(stderr, "%s\n", modules_error ? modules_error : "module error");
        modules_error_free(modules_error);
        return 1;
    }
    modules_error_free(modules_error);

    SemAnalyzer *sa = sem_new(path);
    if (!sem_analyze(sa, loaded)) {
        for (int i = 0; i < sem_error_count(sa); i++) {
            fprintf(stderr, "%s\n", sem_error(sa, i));
        }
        sem_free(sa);
        ast_free(loaded);
        return 1;
    }
    sem_free(sa);

    IrModule *ir = ir_lower(loaded);
    if (ir) ir_set_source_file(ir, path);
    if (!ir) {
        fprintf(stderr, "%s: error: IR lowering failed\n", path);
        ast_free(loaded);
        return 1;
    }
    char *verr = NULL;
    if (!ir_verify(ir, &verr)) {
        fprintf(stderr, "%s: IR verification failed: %s\n",
                path, verr ? verr : "unknown error");
        free(verr);
        ir_free(ir);
        ast_free(loaded);
        return 1;
    }

    char *oerr = NULL;
    if (!optimizer_run(ir, opt_level, &oerr)) {
        fprintf(stderr, "%s: optimizer error: %s\n",
                path, oerr ? oerr : "unknown");
        free(oerr);
        ir_free(ir);
        ast_free(loaded);
        return 1;
    }
    free(oerr);

    /* Re-verify after optimization: passes must preserve validity. */
    if (!ir_verify(ir, &verr)) {
        fprintf(stderr, "%s: IR verification failed after optimization: %s\n",
                path, verr ? verr : "unknown error");
        free(verr);
        ir_free(ir);
        ast_free(loaded);
        return 1;
    }
    free(verr);

    if (dump_ir) ir_dump(ir);

    ir_free(ir);
    ast_free(loaded);
    return 0;
}

/* Parse + analyze only (no IR). */
static int cmd_check(const char *path) {
    char *modules_error = NULL;
    AstNode *program = modules_load_program(path, &modules_error);
    if (!program) {
        fprintf(stderr, "%s\n", modules_error ? modules_error : "module error");
        modules_error_free(modules_error);
        return 1;
    }
    modules_error_free(modules_error);

    SemAnalyzer *sa = sem_new(path);
    int valid = sem_analyze(sa, program);
    for (int i = 0; i < sem_error_count(sa); i++) {
        fprintf(stderr, "%s\n", sem_error(sa, i));
    }
    sem_free(sa);
    ast_free(program);
    return valid ? 0 : 1;
}

/* Derive the default executable path for a source/SIR input path. */
static void derive_out_path(const char *path, char *out, size_t cap) {
    const char *slash = strrchr(path, '/');
    char basebuf[512];
    const char *base = slash ? slash + 1 : path;
    snprintf(basebuf, sizeof(basebuf), "%s", base);
    char *dot = strrchr(basebuf, '.');
    if (dot) *dot = '\0';
    if (slash) {
        snprintf(out, cap, "%.*s%s", (int)(slash - path + 1), path, basebuf);
    } else {
        snprintf(out, cap, "%s", basebuf);
    }
}

/* Emit the object for `ir` at obj_path and link it into out_exe.
 * Returns 0 on success. Shared by `build` and `sir-build`. */
static int link_module(const IrModule *ir, const char *label,
                       const char *obj_path, const char *out_exe) {
    char berr[512];
    if (backend_emit_object(ir, obj_path, berr, sizeof(berr)) != 0) {
        fprintf(stderr, "%s: backend error: %s\n", label, berr);
        return 1;
    }
    const char *rt = ir->bounded_mode ? SURU_BOUNDED_RUNTIME_ARCHIVE
                                      : runtime_archive_path();
    FILE *rt_check = fopen(rt, "r");
    if (!rt_check) {
        fprintf(stderr, "suru: runtime archive not found at '%s'\n", rt);
        return 1;
    }
    fclose(rt_check);
    char cmd[4096];
    const char *wrap = getenv("SURU_BOUNDED_WRAP_ALLOC");
    if (ir->bounded_mode && wrap && wrap[0]) {
        snprintf(cmd, sizeof(cmd),
            "cc \"%s\" \"%s\" -o \"%s\" -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc,--wrap=free "
            "-Wl,-u,__wrap_malloc -Wl,-u,__wrap_calloc -Wl,-u,__wrap_realloc -Wl,-u,__wrap_free",
            obj_path, rt, out_exe);
    } else {
        snprintf(cmd, sizeof(cmd), "cc \"%s\" \"%s\" -o \"%s\"",
                 obj_path, rt, out_exe);
    }
    fflush(stdout);
    int rc = system(cmd);
    if (rc != 0) {
        fprintf(stderr, "suru: linking failed (exit %d)\n", rc);
        return 1;
    }
    remove(obj_path);
    return 0;
}

/* Compile: front end -> IR -> object -> native executable.
 * Output executable path: derived from source (dir/<base>) unless -o given. */
static int parse_bounded_stack_limit(const char *s, long long *out) {
    if (!s || !s[0]) return 0;
    long long v = 0;
    for (const char *p = s; *p; p++) {
        if (*p < '0' || *p > '9') return 0;
        int d = *p - '0';
        if (v > (1073741824LL - d) / 10) return 0;
        v = v * 10 + d;
    }
    if (v <= 0 || v > 1073741824LL) return 0;
    *out = v;
    return 1;
}

static int cmd_build(const char *path, const char *out_override, int opt_level,
                     int bounded, long long bounded_stack_limit,
                     int diagnostics_structured) {
    /* 1. front end through verified IR */
    char *modules_error = NULL;
    AstNode *program = modules_load_program(path, &modules_error);
    if (!program) {
        fprintf(stderr, "%s\n", modules_error ? modules_error : "module error");
        modules_error_free(modules_error);
        return 1;
    }
    modules_error_free(modules_error);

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
    if (ir) {
        ir_set_source_file(ir, path);
        ir->bounded_mode = bounded;
        ir->bounded_stack_limit = bounded_stack_limit > 0 ? bounded_stack_limit
                                                          : 1048576LL;
    }
    if (!ir) {
        fprintf(stderr, "%s: error: IR lowering failed\n", path);
        ast_free(program);
        return 1;
    }
    char *verr = NULL;
    if (!ir_verify(ir, &verr)) {
        const char *detail = diagnostics_structured ? ir_last_verify_detail() : NULL;
        if (detail) {
            fprintf(stderr, "verify_failure %s\n", detail);
        } else {
            fprintf(stderr, "%s: IR verification failed: %s\n",
                    path, verr ? verr : "unknown");
        }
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
        const char *detail = diagnostics_structured ? ir_last_verify_detail() : NULL;
        if (detail) {
            fprintf(stderr, "verify_failure %s\n", detail);
        } else {
            fprintf(stderr, "%s: IR verification failed after optimization: %s\n",
                    path, verr ? verr : "unknown");
        }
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

    int lrc = link_module(ir, path, obj_path, out_exe);
    ir_free(ir);
    ast_free(program);
    if (lrc != 0) return lrc;

    printf("%s\n", out_exe);
    return 0;
}

/* Build then execute the produced binary. */
static int cmd_run(const char *path, int opt_level, int bounded,
                   long long bounded_stack_limit, int diagnostics_structured) {
    char out_exe[1024];
    derive_out_path(path, out_exe, sizeof(out_exe));
    (void)remove(out_exe); /* force rebuild */

    int rc = cmd_build(path, NULL, opt_level, bounded, bounded_stack_limit,
                       diagnostics_structured);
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

/* ---- SIR 1 commands (0.9 M7/M8) ----------------------------------- */

/* sir-dump: read SIR, verify, and print the canonical IR dump. */
static int cmd_sir_dump(const char *path) {
    char *serr = NULL;
    IrModule *ir = sir_read_file(path, &serr);
    if (!ir) {
        fprintf(stderr, "%s: SIR read failed: %s\n", path, serr ? serr : "unknown");
        free(serr);
        return 3;
    }
    char *verr = NULL;
    if (!ir_verify(ir, &verr)) {
        fprintf(stderr, "%s: IR verification failed: %s\n",
                path, verr ? verr : "unknown");
        free(verr);
        ir_free(ir);
        return 3;
    }
    free(verr);
    ir_dump(ir);
    ir_free(ir);
    return 0;
}

/* sir-verify: read SIR and print OK / ERR <class>. */
static int cmd_sir_verify(const char *path) {
    char *serr = NULL;
    IrModule *ir = sir_read_file(path, &serr);
    if (!ir) {
        printf("ERR %s\n", serr ? serr : "read-failure");
        free(serr);
        return 0;
    }
    char *verr = NULL;
    if (!ir_verify(ir, &verr)) {
        printf("ERR %s\n", verr ? verr : "verify-failure");
        free(verr);
        ir_free(ir);
        return 0;
    }
    free(verr);
    ir_free(ir);
    printf("OK\n");
    return 0;
}

/* sir-build: read SIR -> verify -> optimize -> verify -> object -> link.
 * Never touches the C lexer/parser/semantic/IR builder. */
static int cmd_sir_build(const char *path, const char *out_override, int opt_level) {
    char *serr = NULL;
    IrModule *ir = sir_read_file(path, &serr);
    if (!ir) {
        fprintf(stderr, "%s: SIR read failed: %s\n", path, serr ? serr : "unknown");
        free(serr);
        return 3;
    }
    char *verr = NULL;
    if (!ir_verify(ir, &verr)) {
        fprintf(stderr, "%s: IR verification failed: %s\n",
                path, verr ? verr : "unknown");
        free(verr);
        ir_free(ir);
        return 3;
    }
    free(verr);
    char *oerr = NULL;
    if (!optimizer_run(ir, opt_level, &oerr)) {
        fprintf(stderr, "%s: optimizer error: %s\n", path, oerr ? oerr : "unknown");
        free(oerr);
        ir_free(ir);
        return 4;
    }
    free(oerr);
    if (!ir_verify(ir, &verr)) {
        fprintf(stderr, "%s: IR verification failed after optimization: %s\n",
                path, verr ? verr : "unknown");
        free(verr);
        ir_free(ir);
        return 3;
    }
    free(verr);

    char out_exe[1024];
    if (out_override) {
        snprintf(out_exe, sizeof(out_exe), "%s", out_override);
    } else {
        derive_out_path(path, out_exe, sizeof(out_exe));
    }
    char obj_path[1100];
    snprintf(obj_path, sizeof(obj_path), "%s.suru.o", out_exe);
    int rc = link_module(ir, path, obj_path, out_exe);
    ir_free(ir);
    if (rc != 0) return 5;
    printf("%s\n", out_exe);
    return 0;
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
        "  suru sir-dump <file.sir>          Read SIR 1 and dump IR (debug)\n"
        "  suru sir-verify <file.sir>        Read and verify SIR 1\n"
        "  suru sir-build <file.sir> [-o out] [-O0|-O1]  Compile SIR 1 to a native executable\n"
        "  suru build <file> [-o out] [-O0|-O1] [--bounded]  Compile to a native executable\n"
        "  suru run <file> [-O0|-O1] [--bounded]         Build and run\n"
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
    if (strcmp(argv[1], "sir-dump") == 0) {
        if (argc != 3) { usage(stderr); return 2; }
        return cmd_sir_dump(argv[2]);
    }
    if (strcmp(argv[1], "sir-verify") == 0) {
        if (argc != 3) { usage(stderr); return 2; }
        return cmd_sir_verify(argv[2]);
    }
    if (strcmp(argv[1], "sir-build") == 0) {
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
            fprintf(stderr, "suru: invalid sir-build option '%s'\n", argv[i]);
            return 2;
        }
        return cmd_sir_build(argv[2], out, opt);
    }
    if (strcmp(argv[1], "build") == 0) {
        /* Grammar: build <file> [-o <out>] [-O0|-O1] [--bounded] [--bounded-stack-limit=N]. */
        if (argc < 3) { usage(stderr); return 2; }
        const char *out = NULL;
        int opt = 0;
        int bounded = 0;
        int slim_set = 0;
        int diag_structured = 0;
        long long slim = 0;
        for (int i = 3; i < argc; i++) {
            int lvl = parse_opt_flag(argv[i]);
            if (lvl >= 0) { opt = lvl; continue; }
            if (strcmp(argv[i], "--bounded") == 0) { bounded = 1; continue; }
            if (strcmp(argv[i], "--diagnostics=structured") == 0) { diag_structured = 1; continue; }
            if (strncmp(argv[i], "--bounded-stack-limit=", 22) == 0) {
                if (!parse_bounded_stack_limit(argv[i] + 22, &slim)) {
                    fprintf(stderr, "invalid-stack-limit: %s\n", argv[i]);
                    return 2;
                }
                slim_set = 1;
                continue;
            }
            if (strcmp(argv[i], "-o") == 0 && i + 1 < argc) {
                out = argv[++i];
                continue;
            }
            fprintf(stderr, "suru: invalid build option '%s'\n", argv[i]);
            return 2;
        }
        if (slim_set && !bounded) {
            fprintf(stderr, "invalid-stack-limit: --bounded-stack-limit requires --bounded\n");
            return 2;
        }
        return cmd_build(argv[2], out, opt, bounded, slim, diag_structured);
    }
    if (strcmp(argv[1], "run") == 0) {
        if (argc < 3) { usage(stderr); return 2; }
        int opt = 0;
        int bounded = 0;
        int slim_set = 0;
        int diag_structured = 0;
        long long slim = 0;
        for (int i = 3; i < argc; i++) {
            int lvl = parse_opt_flag(argv[i]);
            if (lvl >= 0) { opt = lvl; continue; }
            if (strcmp(argv[i], "--bounded") == 0) { bounded = 1; continue; }
            if (strcmp(argv[i], "--diagnostics=structured") == 0) { diag_structured = 1; continue; }
            if (strncmp(argv[i], "--bounded-stack-limit=", 22) == 0) {
                if (!parse_bounded_stack_limit(argv[i] + 22, &slim)) {
                    fprintf(stderr, "invalid-stack-limit: %s\n", argv[i]);
                    return 2;
                }
                slim_set = 1;
                continue;
            }
            fprintf(stderr, "suru: invalid run option '%s'\n", argv[i]);
            return 2;
        }
        if (slim_set && !bounded) {
            fprintf(stderr, "invalid-stack-limit: --bounded-stack-limit requires --bounded\n");
            return 2;
        }
        return cmd_run(argv[2], opt, bounded, slim, diag_structured);
    }
    fprintf(stderr, "suru: unknown command '%s'\n", argv[1]);
    usage(stderr);
    return 2;
}