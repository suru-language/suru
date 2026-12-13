/*
 * test_lists.c - SURU 0.3 list and collection-iteration tests (M2/M3).
 * Parse + semantic + IR lowering for valid constructs; rejection for
 * invalid ones. Native execution and runtime bounds errors live in the
 * e2e suite.
 */
#include "suru/parser.h"
#include "suru/semantic.h"
#include "suru/ir.h"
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
    snprintf(tmpdir, sizeof(tmpdir), "/tmp/kilo/suru_list_tests");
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

/* Full pipeline; returns 1 if valid through IR verification. */
static int pipeline(const char *name, const char *content, char *first_err,
                    size_t cap, int *out_has_ir_error) {
    const char *path = write_fixture(name, content);
    if (first_err && cap) first_err[0] = '\0';
    if (out_has_ir_error) *out_has_ir_error = 0;

    Parser *p = parser_open(path);
    if (!p) { if (first_err && cap) snprintf(first_err, cap, "open failed"); return 0; }
    AstNode *prog = parser_parse_program(p);
    if (!prog) {
        if (first_err && cap) snprintf(first_err, cap, "%s", parser_error(p));
        parser_close(p);
        return 0;
    }
    parser_close(p);

    SemAnalyzer *sa = sem_new(path);
    int ok = sem_analyze(sa, prog);
    if (!ok && first_err && cap && sem_error_count(sa) > 0) {
        snprintf(first_err, cap, "%s", sem_error(sa, 0));
    }
    sem_free(sa);
    if (!ok) { ast_free(prog); return 0; }

    IrModule *ir = ir_lower(prog);
    if (!ir) {
        if (first_err && cap) snprintf(first_err, cap, "IR lowering failed");
        ast_free(prog);
        return 0;
    }
    char *verr = NULL;
    if (!ir_verify(ir, &verr)) {
        if (first_err && cap) snprintf(first_err, cap, "%s", verr ? verr : "IR verify failed");
        if (out_has_ir_error) *out_has_ir_error = 1;
        free(verr);
        ir_free(ir);
        ast_free(prog);
        return 0;
    }
    free(verr);
    ir_free(ir);
    ast_free(prog);
    return 1;
}

static int accepted(const char *name, const char *content) {
    char err[256];
    int ir_err = 0;
    int ok = pipeline(name, content, err, sizeof(err), &ir_err);
    if (!ok) fprintf(stderr, "  (rejected: %s)\n", err);
    return ok;
}

static int rejected_by_type(const char *name, const char *content);

static int rejected_with(const char *name, const char *content, const char *needle) {
    char err[256];
    int ok = pipeline(name, content, err, sizeof(err), NULL);
    if (ok) return 0;
    return needle && strstr(err, needle) != NULL;
}

#define TOP(body) body

static void test_valid_lists(void) {
    CHECK(accepted("v_int.suru",
        "hold xs as list{1, 2, 3}\nshow xs\nshow xs at 0\n"), "Int list valid");
    CHECK(accepted("v_text.suru",
        "hold xs as list{text{a}, text{b}}\nshow xs\nshow xs at 1\n"), "Text list valid");
    CHECK(accepted("v_bool.suru",
        "hold xs as list{true, false}\nshow xs\nshow xs at 0\n"), "Bool list valid");
    CHECK(accepted("v_len.suru",
        "hold xs as list{1, 2}\nhold n as invoke length using xs\nshow n\n"),
          "length valid");
    CHECK(accepted("v_len_stmt.suru",
        "hold xs as list{1, 2}\ninvoke length using xs\n"),
          "length in statement position valid");
    CHECK(accepted("v_index_paren.suru",
        "hold xs as list{10, 20, 30}\nhold i as 1\nshow xs at (i plus 1)\n"),
          "parenthesized index valid");
    CHECK(accepted("v_index_tight.suru",
        "hold xs as list{10, 20}\nshow xs at 0 plus 1\n"),
          "index binds tighter than plus");
    CHECK(accepted("v_param.suru",
        "weave first taking xs as List of Int gives Int\n"
        "    give xs at 0\n"
        "finish weave\n"
        "show invoke first using list{5, 6}\n"), "list parameter and return valid");
    CHECK(accepted("v_return_list.suru",
        "weave make gives List of Text\n"
        "    give list{text{x}}\n"
        "finish weave\n"
        "show invoke make using\n"), "list return valid");
    CHECK(accepted("v_rebound.suru",
        "vary xs as list{1}\nset xs to list{2, 3}\nshow xs\n"), "vary list rebinding valid");
    CHECK(accepted("v_filter_len.suru",
        "weave inc taking n as Int gives Int\n    give n plus 1\nfinish weave\n"
        "hold xs as list{1, 2}\nshow (invoke length using xs) plus 1\n"),
          "length result used in arithmetic valid");
}

static void test_valid_iteration(void) {
    CHECK(accepted("v_each.suru",
        "hold xs as list{1, 2, 3}\n"
        "repeat each x in xs\n    show x\nfinish repeat\n"), "repeat each valid");
    CHECK(accepted("v_each_text.suru",
        "hold xs as list{text{a}, text{b}}\n"
        "repeat each x in xs\n    show x\nfinish repeat\n"), "repeat each text valid");
    CHECK(accepted("v_each_nested.suru",
        "hold xs as list{1, 2}\n"
        "repeat each a in xs\n"
        "    repeat each b in xs\n"
        "        show a times b\n"
        "    finish repeat\n"
        "finish repeat\n"), "nested repeat each valid");
    CHECK(accepted("v_each_control.suru",
        "hold xs as list{1, 2, 3}\n"
        "repeat each x in xs\n"
        "    choose\n"
        "        when x is 2\n"
        "            skip repeat\n"
        "        when x is 3\n"
        "            leave repeat\n"
        "    finish choose\n"
        "    show x\n"
        "finish repeat\n"), "skip/leave in repeat each valid");
    CHECK(accepted("v_each_fn.suru",
        "weave sum taking xs as List of Int gives Int\n"
        "    vary total as 0\n"
        "    repeat each x in xs\n"
        "        set total to total plus x\n"
        "    finish repeat\n"
        "    give total\n"
        "finish weave\n"
        "show invoke sum using list{1, 2, 3}\n"), "iteration in typed function valid");
}

static void test_invalid_lists(void) {
    CHECK(rejected_with("e_mixed.suru",
        "hold xs as list{1, text{a}}\n", "same type"), "mixed list rejected");
    CHECK(rejected_with("e_empty.suru",
        "hold xs as list{}\n", "empty list"), "empty list rejected");
    CHECK(rejected_with("e_nested.suru",
        "hold xs as list{list{1}, list{2}}\n", "nested"), "nested list rejected");
    CHECK(rejected_with("e_index_int.suru",
        "show 5 at 0\n", "requires a List"), "indexing non-list rejected");
    CHECK(rejected_with("e_index_text.suru",
        "hold xs as list{1}\nshow xs at text{a}\n", "must be Int"),
          "text index rejected");
    CHECK(rejected_with("e_list_eq.suru",
        "hold xs as list{1}\nhold ys as list{1}\nshow xs is ys\n",
        "equality on collection"), "list equality rejected");
    CHECK(rejected_with("e_len_zero.suru",
        "show invoke length using\n", "exactly 1 argument"), "length no arg rejected");
    CHECK(rejected_with("e_len_two.suru",
        "hold xs as list{1}\nshow invoke length using xs, xs\n",
        "exactly 1 argument"), "length two args rejected");
    CHECK(rejected_by_type("e_len_int.suru",
        "show invoke length using 5\n"), "length non-list rejected");
    CHECK(rejected_with("e_listofnested.suru",
        "weave f taking xs as List of List of Int\n    show 1\nfinish weave\n",
        "nested collection"), "List of List rejected");
}

/* separate helper because the message differs (argument position) */
static int rejected_by_type(const char *name, const char *content) {
    char err[256];
    int ok = pipeline(name, content, err, sizeof(err), NULL);
    return !ok && strstr(err, "List or Map argument") != NULL;
}

static void test_invalid_iteration(void) {
    CHECK(rejected_with("e_each_int.suru",
        "repeat each x in 5\n    show x\nfinish repeat\n", "requires a List"),
          "iteration over Int rejected");
    CHECK(rejected_with("e_each_scope.suru",
        "hold xs as list{1}\n"
        "repeat each x in xs\n    show x\nfinish repeat\n"
        "show x\n", "undefined identifier"), "iteration variable scope rejected");
    CHECK(rejected_with("e_each_immutable.suru",
        "hold xs as list{1}\n"
        "repeat each x in xs\n    set x to 2\nfinish repeat\n", "immutable"),
          "iteration variable immutable");
    CHECK(rejected_with("e_each_leave_out.suru",
        "leave repeat\n", "outside a loop"), "leave outside loop rejected");
}

int main(void) {
    make_tmpdir();
    test_valid_lists();
    test_valid_iteration();
    test_invalid_lists();

    test_invalid_iteration();
    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
