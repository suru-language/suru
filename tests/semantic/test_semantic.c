/*
 * test_semantic.c - Semantic analysis tests for Milestone 4.
 * Covers: valid programs pass; immutability, undefined identifiers,
 * redeclaration, type errors, unknown function, duplicate functions,
 * and entry-point rules are rejected with good diagnostics.
 */
#include "suru/parser.h"
#include "suru/semantic.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static int failures = 0;
static int checks = 0;

#define CHECK(cond, msg) do { \
    checks++; \
    if (!(cond)) { \
        failures++; \
        fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, (msg)); \
    } \
} while (0)

static char tmpdir[256];

static void make_tmpdir(void) {
    snprintf(tmpdir, sizeof(tmpdir), "/tmp/kilo/suru_semantic_tests");
    mkdir("/tmp/kilo", 0755);
    mkdir(tmpdir, 0755);
}

static const char *write_fixture(const char *name, const char *content) {
    static char path[512];
    snprintf(path, sizeof(path), "%s/%s", tmpdir, name);
    FILE *f = fopen(path, "w");
    if (!f) { perror("fixture"); exit(1); }
    fputs(content, f);
    fclose(f);
    return path;
}

/* Returns 1 if the program is valid, 0 if rejected.
 * first_err (if non-NULL, size = first_err_cap) receives the first error msg. */
static int analyze(const char *name, const char *content, char *first_err,
                   size_t first_err_cap) {
    const char *path = write_fixture(name, content);
    if (first_err && first_err_cap > 0) first_err[0] = '\0';
    Parser *p = parser_open(path);
    if (!p) {
        if (first_err && first_err_cap) snprintf(first_err, first_err_cap, "%s", "open failed");
        return 0;
    }
    AstNode *prog = parser_parse_program(p);
    if (!prog) {
        if (first_err && first_err_cap) snprintf(first_err, first_err_cap, "%s", parser_error(p));
        parser_close(p);
        return 0;
    }
    parser_close(p);

    SemAnalyzer *sa = sem_new(path);
    int valid = sem_analyze(sa, prog);
    if (!valid && first_err && first_err_cap) {
        if (sem_error_count(sa) > 0 &&
            sem_error(sa, 0)[0] != '\0') {
            snprintf(first_err, first_err_cap, "%s", sem_error(sa, 0));
        }
    }
    sem_free(sa);
    ast_free(prog);
    return valid;
}

#define OK_ANALYZE(code) analyze("ok.suru", code, NULL, 0)

#define WRAP_MAIN(body) "craft main\n" body "finish craft\n"

static void test_valid_programs(void) {
    CHECK(analyze("v1.suru", WRAP_MAIN(
        "    hold x as 10\n"
        "    vary y as 20\n"
        "    set y to x plus y\n"
        "    show y\n"), NULL), "basic decl/assign/show valid");

    CHECK(analyze("v2.suru", WRAP_MAIN(
        "    hold a as text{hi}\n"
        "    hold b as a is text{hi}\n"
        "    show b\n"), NULL), "text equality valid");

    CHECK(analyze("v3.suru", WRAP_MAIN(
        "    choose\n"
        "        when true\n"
        "            show 1\n"
        "        otherwise\n"
        "            show 2\n"
        "    finish choose\n"), NULL), "choose with bool cond valid");

    CHECK(analyze("v4.suru",
        "craft helper\n"
        "    show 99\n"
        "finish craft\n"
        WRAP_MAIN(
        "    invoke helper using\n"), NULL), "forward+backward call valid");

    CHECK(analyze("v5.suru", WRAP_MAIN(
        "    hold a as 1\n"
        "    choose\n"
        "        when true\n"
        "            hold b as 2\n"
        "            show b\n"
        "        otherwise\n"
        "            show 0\n"
        "    finish choose\n"
        "    show a\n"), NULL), "block-scoped decl valid");

    /* shadowing in inner scope is allowed */
    CHECK(analyze("v6.suru", WRAP_MAIN(
        "    hold a as 1\n"
        "    choose\n"
        "        when true\n"
        "            hold a as 2\n"
        "            show a\n"
        "        otherwise\n"
        "            show 0\n"
        "    finish choose\n"), NULL), "shadowing valid");

    CHECK(analyze("v7.suru", WRAP_MAIN(
        "    hold neg as minus 5\n"
        "    show neg\n"), NULL), "unary minus on int valid");

    CHECK(analyze("v8.suru", WRAP_MAIN(
        "    show not true\n"), NULL), "not on bool valid");
}

static void test_immutability(void) {
    char err[256]; err[0] = 0;
    CHECK(analyze("e_imm.suru", WRAP_MAIN(
        "    hold x as 1\n"
        "    set x to 2\n"), err) == 0, "set on hold rejected");
    CHECK(err && strstr(err, "immutable") != NULL, "immutability message");
}

static void test_undefined(void) {
    char err[256]; err[0] = 0;
    CHECK(analyze("e_undef.suru", WRAP_MAIN(
        "    show y\n"), err) == 0, "undefined ident rejected");
    CHECK(err && strstr(err, "undefined") != NULL, "undefined message");

    err[0] = 0;
    CHECK(analyze("e_undef_assign.suru", WRAP_MAIN(
        "    set q to 3\n"), err) == 0, "assign to undefined rejected");
    CHECK(err && strstr(err, "undeclared") != NULL, "undeclared message");
}

static void test_redeclaration(void) {
    char err[256]; err[0] = 0;
    CHECK(analyze("e_redecl.suru", WRAP_MAIN(
        "    hold x as 1\n"
        "    hold x as 2\n"), err) == 0, "redeclare in same scope rejected");
    CHECK(err && strstr(err, "already declared") != NULL, "redeclare message");
}

static void test_type_errors(void) {
    char err[256]; err[0] = 0;
    CHECK(analyze("e_ty1.suru", WRAP_MAIN(
        "    hold x as text{a} plus 3\n"), err) == 0,
          "text plus int rejected");
    CHECK(err && strstr(err, "Int") != NULL, "type error mentions Int");

    err[0] = 0;
    CHECK(analyze("e_ty2.suru", WRAP_MAIN(
        "    hold x as 1 is text{a}\n"), err) == 0,
          "int is text rejected");
    CHECK(err && strstr(err, "same type") != NULL, "equality type message");

    err[0] = 0;
    CHECK(analyze("e_ty3.suru", WRAP_MAIN(
        "    hold x as 1 and true\n"), err) == 0,
          "and on non-bool rejected");

    err[0] = 0;
    CHECK(analyze("e_ty4.suru", WRAP_MAIN(
        "    hold x as not 5\n"), err) == 0,
          "not on int rejected");

    err[0] = 0;
    CHECK(analyze("e_ty5.suru", WRAP_MAIN(
        "    vary x as 1\n"
        "    set x to text{a}\n"), err) == 0,
          "assign type mismatch rejected");
}

static void test_condition_must_be_bool(void) {
    char err[256]; err[0] = 0;
    CHECK(analyze("e_cond.suru", WRAP_MAIN(
        "    choose\n"
        "        when 5\n"
        "            show 1\n"
        "    finish choose\n"), err) == 0, "int condition rejected");
    CHECK(err && strstr(err, "Bool") != NULL, "condition message mentions Bool");
}

static void test_unknown_function(void) {
    char err[256]; err[0] = 0;
    CHECK(analyze("e_fn.suru", WRAP_MAIN(
        "    invoke nosuch using\n"), err) == 0, "unknown function rejected");
    CHECK(err && strstr(err, "undefined function") != NULL, "unknown fn message");
}

static void test_duplicate_function(void) {
    char err[256]; err[0] = 0;
    CHECK(analyze("e_dup.suru",
        "craft main\n    show 1\nfinish craft\n"
        "craft main\n    show 2\nfinish craft\n", err) == 0,
          "duplicate main rejected");
    CHECK(err && strstr(err, "duplicate") != NULL, "duplicate message");
}

static void test_entry_point(void) {
    char err[256]; err[0] = 0;
    CHECK(analyze("e_main.suru",
        "craft helper\n    show 1\nfinish craft\n", err) == 0,
          "missing main rejected");
    CHECK(err && strstr(err, "entry point") != NULL, "entry point message");
}

int main(void) {
    make_tmpdir();
    test_valid_programs();
    test_immutability();
    test_undefined();
    test_redeclaration();
    test_type_errors();
    test_condition_must_be_bool();
    test_unknown_function();
    test_duplicate_function();
    test_entry_point();
    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
