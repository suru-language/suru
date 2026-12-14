/*
 * test_functions.c - SURU 0.2 function feature tests (M2).
 * Covers typed parameters, argument count/type checking, return values,
 * return-path analysis, forward calls, recursion, and globals.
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
    snprintf(tmpdir, sizeof(tmpdir), "/tmp/kilo/suru_fn_tests");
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

/* Analyze; returns 1 valid. err buffer (if given) gets the first error. */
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
static void test_valid_functions(void) {
    /* zero-parameter function */
    CHECK(analyze("v_zero.suru",
        "weave greet\n"
        "    show text{hi}\n"
        "finish weave\n"
        "invoke greet using\n", NULL, 0), "zero-param function valid");

    /* one parameter */
    CHECK(analyze("v_one.suru",
        "weave double taking n as Int gives Int\n"
        "    give n times 2\n"
        "finish weave\n"
        "show invoke double using 21\n", NULL, 0), "one-param function valid");

    /* multiple parameters, mixed types */
    CHECK(analyze("v_multi.suru",
        "weave merge taking a as Text, b as Int gives Text\n"
        "    give a\n"
        "finish weave\n"
        "show invoke merge using text{x}, 1\n", NULL, 0), "multi-param function valid");

    /* Bool parameter and return */
    CHECK(analyze("v_bool.suru",
        "weave neg taking b as Bool gives Bool\n"
        "    give not b\n"
        "finish weave\n"
        "show invoke neg using true\n", NULL, 0), "Bool param/return valid");

    /* forward call (callee declared later) */
    CHECK(analyze("v_forward.suru",
        "show invoke later using 1\n"
        "weave later taking n as Int gives Int\n"
        "    give n\n"
        "finish weave\n", NULL, 0), "forward call valid");

    /* direct recursion */
    CHECK(analyze("v_rec.suru",
        "weave fact taking n as Int gives Int\n"
        "    choose\n"
        "        when n at most 1\n"
        "            give 1\n"
        "        otherwise\n"
        "            give n times invoke fact using n minus 1\n"
        "    finish choose\n"
        "finish weave\n", NULL, 0), "direct recursion valid");

    /* mutual recursion */
    CHECK(analyze("v_mutual.suru",
        "weave even taking n as Int gives Bool\n"
        "    choose\n"
        "        when n is 0\n"
        "            give true\n"
        "        otherwise\n"
        "            give invoke odd using n minus 1\n"
        "    finish choose\n"
        "finish weave\n"
        "weave odd taking n as Int gives Bool\n"
        "    choose\n"
        "        when n is 0\n"
        "            give false\n"
        "        otherwise\n"
        "            give invoke even using n minus 1\n"
        "    finish choose\n"
        "finish weave\n", NULL, 0), "mutual recursion valid");

    /* Nothing function with bare give (early return) */
    CHECK(analyze("v_nothing.suru",
        "weave stop taking n as Int\n"
        "    choose\n"
        "        when n above 10\n"
        "            give\n"
        "        otherwise\n"
        "            show n\n"
        "    finish choose\n"
        "finish weave\n"
        "invoke stop using 5\n", NULL, 0), "Nothing function with bare give valid");

    /* globals: read from function, set a vary global from a function */
    CHECK(analyze("v_globals.suru",
        "vary counter as 0\n"
        "weave bump\n"
        "    set counter to counter plus 1\n"
        "finish weave\n"
        "invoke bump using\n"
        "show counter\n", NULL, 0), "global read/set from function valid");

    /* hold global is immutable but readable */
    CHECK(analyze("v_holdglobal.suru",
        "hold limit as 10\n"
        "weave show_limit\n"
        "    show limit\n"
        "finish weave\n"
        "invoke show_limit using\n", NULL, 0), "hold global readable in function");

    /* parenthesized expression */
    CHECK(analyze("v_parens.suru",
        "show (1 plus 2) times 3\n", NULL, 0), "parenthesized expression valid");

    /* parenthesized nested call with multiple arguments */
    CHECK(analyze("v_nested_paren.suru",
        "weave sum taking a as Int, b as Int gives Int\n"
        "    give a plus b\n"
        "finish weave\n"
        "weave mul taking a as Int, b as Int gives Int\n"
        "    give a times b\n"
        "finish weave\n"
        "show invoke sum using (invoke mul using 2, 3), 4\n", NULL, 0),
          "parenthesized nested call valid");

    /* multiple nesting levels */
    CHECK(analyze("v_nested_deep.suru",
        "weave inc taking n as Int gives Int\n"
        "    give n plus 1\n"
        "finish weave\n"
        "show invoke inc using (invoke inc using (invoke inc using 1))\n", NULL, 0),
          "deeply nested parenthesized calls valid");

    /* unparenthesized nested single-argument call is unambiguous */
    CHECK(analyze("v_nested_single.suru",
        "weave inc taking n as Int gives Int\n"
        "    give n plus 1\n"
        "finish weave\n"
        "show invoke inc using invoke inc using 1\n", NULL, 0),
          "single-argument nested call valid");

    /* call as expression argument source */
    CHECK(analyze("v_nested.suru",
        "weave inc taking n as Int gives Int\n"
        "    give n plus 1\n"
        "finish weave\n"
        "show invoke inc using invoke inc using 1\n", NULL, 0),
          "nested invocation valid");
}

static void test_invalid_functions(void) {
    CHECK(rejected_with("e_arity.suru",
        "weave f taking a as Int gives Int\n"
        "    give a\n"
        "finish weave\n"
        "show invoke f using 1, 2\n", "expects 1 argument"), "arity mismatch rejected");

    CHECK(rejected_with("e_arity0.suru",
        "weave f taking a as Int gives Int\n"
        "    give a\n"
        "finish weave\n"
        "show invoke f using\n", "expects 1 argument"), "missing argument rejected");

    CHECK(rejected_with("e_argtype.suru",
        "weave f taking a as Int gives Int\n"
        "    give a\n"
        "finish weave\n"
        "show invoke f using text{x}\n", "expected Int"), "argument type mismatch rejected");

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

    CHECK(rejected_with("e_noreturn3.suru",
        "weave f taking a as Int gives Int\n"
        "    choose\n"
        "        when a above 0\n"
        "            give a\n"
        "        otherwise\n"
        "            show a\n"
        "    finish choose\n"
        "finish weave\n"
        "show invoke f using 1\n", "may finish without returning"),
          "otherwise arm without give rejected for return path");

    CHECK(rejected_with("e_baregive.suru",
        "weave f gives Int\n"
        "    give\n"
        "finish weave\n"
        "show invoke f using\n", "bare 'give'"), "bare give in typed function rejected");

    CHECK(rejected_with("e_valuegive.suru",
        "weave f\n"
        "    give 5\n"
        "finish weave\n"
        "invoke f using\n", "cannot return a value"), "value give in Nothing function rejected");

    CHECK(rejected_with("e_givetop.suru",
        "give 5\n", "outside a function"), "give at top level rejected");

    CHECK(rejected_with("e_unknownfn.suru",
        "invoke ghost using\n", "undefined function"), "unknown function rejected");

    CHECK(rejected_with("e_dupfn.suru",
        "weave f\n    show 1\nfinish weave\n"
        "weave f\n    show 2\nfinish weave\n", "duplicate function"),
          "duplicate function rejected");

    CHECK(rejected_with("e_dupparam.suru",
        "weave f taking a as Int, a as Int gives Int\n"
        "    give a\n"
        "finish weave\n", "duplicate parameter"), "duplicate parameter rejected");

    CHECK(rejected_with("e_paramimmutable.suru",
        "weave f taking a as Int\n"
        "    set a to 2\n"
        "finish weave\n"
        "invoke f using 1\n", "immutable"), "parameter assignment rejected");

    CHECK(rejected_with("e_nothingvalue.suru",
        "weave f\n    show 1\nfinish weave\n"
        "show invoke f using\n", "returns Nothing"), "Nothing function as value rejected");

    CHECK(rejected_with("e_badtype.suru",
        "weave f taking a as Weird\n"
        "    show a\n"
        "finish weave\n", "type name"), "unknown type name rejected");

    CHECK(rejected_with("e_nested_comma.suru",
        "weave sum taking a as Int, b as Int gives Int\n"
        "    give a plus b\n"
        "finish weave\n"
        "show invoke sum using invoke sum using 1, 2, 3\n",
        "parenthesized"), "ambiguous nested call rejected with hint");

    CHECK(rejected_with("e_trailing_comma.suru",
        "show invoke length using 1,\n", "expected expression"),
          "trailing comma rejected");

    CHECK(rejected_with("e_double_comma.suru",
        "weave f taking a as Int, b as Int gives Int\n"
        "    give a\n"
        "finish weave\n"
        "show invoke f using 1,, 2\n", "expected expression"),
          "double comma rejected");

    CHECK(rejected_with("e_craft.suru",
        "craft main\n    show 1\nfinish craft\n", "weave"), "craft rejected with weave hint");
}

int main(void) {
    make_tmpdir();
    test_valid_functions();
    test_invalid_functions();
    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
