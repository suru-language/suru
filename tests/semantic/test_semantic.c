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


/* Validate that code is REJECTED and first error contains `needle`. */
static int rejected_with(const char *name, const char *content, const char *needle) {
    char buf[256];
    int valid = analyze(name, content, buf, sizeof(buf));
    if (valid) return 0;
    return needle && strstr(buf, needle) != NULL;
}

#define WRAP_MAIN(body) "craft main\n" body "finish craft\n"

static void test_valid_programs(void) {
    CHECK(analyze("v1.suru", WRAP_MAIN(
        "    hold x as 10\n"
        "    vary y as 20\n"
        "    set y to x plus y\n"
        "    show y\n"), NULL, 0), "basic decl/assign/show valid");

    CHECK(analyze("v2.suru", WRAP_MAIN(
        "    hold a as text{hi}\n"
        "    hold b as a is text{hi}\n"
        "    show b\n"), NULL, 0), "text equality valid");

    CHECK(analyze("v3.suru", WRAP_MAIN(
        "    choose\n"
        "        when true\n"
        "            show 1\n"
        "        otherwise\n"
        "            show 2\n"
        "    finish choose\n"), NULL, 0), "choose with bool cond valid");

    CHECK(analyze("v4.suru",
        "craft helper\n"
        "    show 99\n"
        "finish craft\n"
        WRAP_MAIN(
        "    invoke helper using\n"), NULL, 0), "forward+backward call valid");

    CHECK(analyze("v5.suru", WRAP_MAIN(
        "    hold a as 1\n"
        "    choose\n"
        "        when true\n"
        "            hold b as 2\n"
        "            show b\n"
        "        otherwise\n"
        "            show 0\n"
        "    finish choose\n"
        "    show a\n"), NULL, 0), "block-scoped decl valid");

    /* shadowing in inner scope is allowed */
    CHECK(analyze("v6.suru", WRAP_MAIN(
        "    hold a as 1\n"
        "    choose\n"
        "        when true\n"
        "            hold a as 2\n"
        "            show a\n"
        "        otherwise\n"
        "            show 0\n"
        "    finish choose\n"), NULL, 0), "shadowing valid");

    CHECK(analyze("v7.suru", WRAP_MAIN(
        "    hold neg as minus 5\n"
        "    show neg\n"), NULL, 0), "unary minus on int valid");

    CHECK(analyze("v8.suru", WRAP_MAIN(
        "    show not true\n"), NULL, 0), "not on bool valid");
}

static void test_immutability(void) {
    CHECK(rejected_with("e_imm.suru", WRAP_MAIN(
        "    hold x as 1\n"
        "    set x to 2\n"), "immutable"), "set on hold rejected with message");
}

static void test_undefined(void) {
    CHECK(rejected_with("e_undef.suru", WRAP_MAIN(
        "    show y\n"), "undefined"), "undefined ident rejected");
    CHECK(rejected_with("e_undef_assign.suru", WRAP_MAIN(
        "    set q to 3\n"), "undeclared"), "assign to undefined rejected");
}

static void test_redeclaration(void) {
    CHECK(rejected_with("e_redecl.suru", WRAP_MAIN(
        "    hold x as 1\n"
        "    hold x as 2\n"), "already declared"), "redeclare rejected");
}

static void test_type_errors(void) {
    CHECK(rejected_with("e_ty1.suru", WRAP_MAIN(
        "    hold x as text{a} plus 3\n"), "Int"), "text plus int rejected");
    CHECK(rejected_with("e_ty2.suru", WRAP_MAIN(
        "    hold x as 1 is text{a}\n"), "same type"), "int is text rejected");
    CHECK(rejected_with("e_ty3.suru", WRAP_MAIN(
        "    hold x as 1 and true\n"), "Bool"), "and on non-bool rejected");
    CHECK(rejected_with("e_ty4.suru", WRAP_MAIN(
        "    hold x as not 5\n"), "Bool"), "not on int rejected");
    CHECK(rejected_with("e_ty5.suru", WRAP_MAIN(
        "    vary x as 1\n"
        "    set x to text{a}\n"), "mismatch"), "assign mismatch rejected");
}

static void test_condition_must_be_bool(void) {
    CHECK(rejected_with("e_cond.suru", WRAP_MAIN(
        "    choose\n"
        "        when 5\n"
        "            show 1\n"
        "    finish choose\n"), "Bool"), "int condition rejected");
}

static void test_unknown_function(void) {
    CHECK(rejected_with("e_fn.suru", WRAP_MAIN(
        "    invoke nosuch using\n"), "undefined function"),
        "unknown function rejected");
}

static void test_duplicate_function(void) {
    CHECK(rejected_with("e_dup.suru",
        "craft main\n    show 1\nfinish craft\n"
        "craft main\n    show 2\nfinish craft\n", "duplicate"),
        "duplicate main rejected");
}

static void test_entry_point(void) {
    CHECK(rejected_with("e_main.suru",
        "craft helper\n    show 1\nfinish craft\n", "entry point"),
        "missing main rejected");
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
