/*
 * test_semantic.c - Semantic analysis tests for SURU 0.2.
 * Covers: valid programs; immutability (hold + params); undefined /
 * undeclared; redeclaration; types; entry rules (no `main` required);
 * function arity/types; return-path analysis; loop control legality.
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

static int analyze(const char *name, const char *content, char *first_err,
                   size_t first_err_cap) {
    const char *path = write_fixture(name, content);
    if (first_err && first_err_cap) first_err[0] = '\0';
    Parser *p = parser_open(path);
    if (!p) {
        if (first_err && first_err_cap) snprintf(first_err, first_err_cap, "open failed");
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
    if (!valid && first_err && first_err_cap && sem_error_count(sa) > 0) {
        snprintf(first_err, first_err_cap, "%s", sem_error(sa, 0));
    }
    sem_free(sa);
    ast_free(prog);
    return valid;
}

static int rejected_with(const char *name, const char *content, const char *needle) {
    char buf[256];
    int valid = analyze(name, content, buf, sizeof(buf));
    if (valid) return 0;
    return needle && strstr(buf, needle) != NULL;
}

/* ------------------------------------------------------------------ */
static void test_valid_programs(void) {
    CHECK(analyze("v1.suru",
        "hold x as 10\n"
        "vary y as 20\n"
        "set y to x plus y\n"
        "show y\n", NULL, 0), "basic decl/assign/show valid");

    CHECK(analyze("v2.suru",
        "hold a as text{hi}\n"
        "hold b as a is text{hi}\n"
        "show b\n", NULL, 0), "text equality valid");

    CHECK(analyze("v3.suru",
        "choose\n"
        "    when true\n"
        "        show 1\n"
        "    otherwise\n"
        "        show 2\n"
        "finish choose\n", NULL, 0), "choose with bool cond valid");

    CHECK(analyze("v4.suru",
        "weave helper\n"
        "    show 99\n"
        "finish weave\n"
        "invoke helper using\n", NULL, 0), "forward+backward call valid");

    CHECK(analyze("v5.suru",
        "hold a as 1\n"
        "choose\n"
        "    when true\n"
        "        hold b as 2\n"
        "        show b\n"
        "    otherwise\n"
        "        show 0\n"
        "finish choose\n"
        "show a\n", NULL, 0), "block-scoped decl valid");

    CHECK(analyze("v6.suru",
        "hold a as 1\n"
        "choose\n"
        "    when true\n"
        "        hold a as 2\n"
        "        show a\n"
        "    otherwise\n"
        "        show 0\n"
        "finish choose\n", NULL, 0), "shadowing valid");

    CHECK(analyze("v7.suru",
        "hold neg as minus 5\n"
        "show neg\n", NULL, 0), "unary minus on int valid");

    CHECK(analyze("v8.suru",
        "show not true\n", NULL, 0), "not on bool valid");

    /* no main function required in 0.2 */
    CHECK(analyze("v_nomain.suru",
        "weave helper\n    show 1\nfinish weave\n"
        "invoke helper using\n", NULL, 0), "no main function required");

    /* a function literally named main is just a normal function */
    CHECK(analyze("v_namedmain.suru",
        "weave main\n    show 1\nfinish weave\n"
        "invoke main using\n", NULL, 0), "weave main is ordinary");
}

static void test_process_builtins(void) {
    CHECK(analyze("v_args.suru",
        "show invoke argument_count using\n"
        "show invoke argument using 0\n"
        "show invoke file_exists using text{x}\n", NULL, 0),
        "process builtins valid in value position");

    CHECK(analyze("v_fail.suru",
        "invoke fail_with using 1, text{stop}\n", NULL, 0),
        "fail_with valid as a statement");

    CHECK(rejected_with("e_fail_value.suru",
        "show invoke fail_with using 1, text{stop}\n",
        "does not return a value"), "fail_with in value position rejected");

    CHECK(rejected_with("e_arg_type.suru",
        "show invoke argument using text{0}\n", "must be Int"),
        "argument index must be Int");

    CHECK(rejected_with("e_arg_arity.suru",
        "show invoke argument using\n", "expects 1 argument"),
        "argument arity rejected");

    CHECK(rejected_with("e_count_arity.suru",
        "show invoke argument_count using 1\n", "expects no arguments"),
        "argument_count arity rejected");

    CHECK(rejected_with("e_fail_code.suru",
        "invoke fail_with using text{1}, text{stop}\n", "code must be Int"),
        "fail_with code must be Int");

    CHECK(rejected_with("e_fail_msg.suru",
        "invoke fail_with using 1, 2\n", "message must be Text"),
        "fail_with message must be Text");

    CHECK(rejected_with("e_fail_arity.suru",
        "invoke fail_with using 1\n", "expects 2 arguments"),
        "fail_with arity rejected");

    CHECK(rejected_with("e_exists_type.suru",
        "show invoke file_exists using 5\n", "requires a Text path"),
        "file_exists path must be Text");

    CHECK(rejected_with("e_exists_arity.suru",
        "show invoke file_exists using\n", "expects 1 argument"),
        "file_exists arity rejected");
}

static void test_immutability(void) {
    CHECK(rejected_with("e_imm.suru",
        "hold x as 1\n"
        "set x to 2\n", "immutable"), "set on hold rejected");
}

static void test_undefined(void) {
    CHECK(rejected_with("e_undef.suru",
        "show y\n", "undefined"), "undefined ident rejected");

    CHECK(rejected_with("e_undef_assign.suru",
        "set q to 3\n", "undeclared"), "assign to undefined rejected");
}

static void test_redeclaration(void) {
    CHECK(rejected_with("e_redecl.suru",
        "hold x as 1\n"
        "hold x as 2\n", "already declared"), "redeclare in same scope rejected");
}

static void test_type_errors(void) {
    CHECK(rejected_with("e_ty1.suru",
        "hold x as text{a} plus 3\n", "Int"), "text plus int rejected");

    CHECK(rejected_with("e_ty2.suru",
        "hold x as 1 is text{a}\n", "same type"), "int is text rejected");

    CHECK(rejected_with("e_ty3.suru",
        "hold x as 1 and true\n", "Bool"), "and on non-bool rejected");

    CHECK(rejected_with("e_ty4.suru",
        "hold x as not 5\n", "Bool"), "not on int rejected");

    CHECK(rejected_with("e_ty5.suru",
        "vary x as 1\n"
        "set x to text{a}\n", "mismatch"), "assign type mismatch rejected");
}

static void test_conditions_must_be_bool(void) {
    CHECK(rejected_with("e_cond.suru",
        "choose\n"
        "    when 5\n"
        "        show 1\n"
        "finish choose\n", "Bool"), "int when-condition rejected");

    CHECK(rejected_with("e_loopcond.suru",
        "repeat while 5\n"
        "    show 1\n"
        "finish repeat\n", "Bool"), "int loop condition rejected");
}

static void test_function_errors(void) {
    CHECK(rejected_with("e_fn.suru",
        "invoke nosuch using\n", "undefined function"), "unknown function rejected");

    CHECK(rejected_with("e_dup.suru",
        "weave f\n    show 1\nfinish weave\n"
        "weave f\n    show 2\nfinish weave\n", "duplicate function"),
          "duplicate function rejected");

    CHECK(rejected_with("e_arity.suru",
        "weave f taking a as Int gives Int\n"
        "    give a\n"
        "finish weave\n"
        "show invoke f using 1, 2\n", "expects 1 argument"), "arity mismatch rejected");

    CHECK(rejected_with("e_retype.suru",
        "weave f gives Int\n"
        "    give text{nope}\n"
        "finish weave\n"
        "show invoke f using\n", "return type mismatch"), "wrong return type rejected");

    CHECK(rejected_with("e_noreturn.suru",
        "weave f gives Int\n"
        "    hold a as 1\n"
        "finish weave\n"
        "show invoke f using\n", "may finish without returning"),
          "missing return path rejected");

    CHECK(rejected_with("e_noreturn2.suru",
        "weave f taking a as Int gives Int\n"
        "    choose\n"
        "        when a above 0\n"
        "            give a\n"
        "    finish choose\n"
        "finish weave\n"
        "show invoke f using 1\n", "may finish without returning"),
          "choose without otherwise rejected for return path");
}

int main(void) {
    make_tmpdir();
    test_valid_programs();
    test_process_builtins();
    test_immutability();
    test_undefined();
    test_redeclaration();
    test_type_errors();
    test_conditions_must_be_bool();
    test_function_errors();
    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
