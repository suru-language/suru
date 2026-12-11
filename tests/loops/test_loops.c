/*
 * test_loops.c - SURU 0.2 loop feature tests (M3).
 * Covers repeat while, leave/skip (including nested), loop scopes,
 * conditions, and invalid loop-control uses.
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
    snprintf(tmpdir, sizeof(tmpdir), "/tmp/kilo/suru_loop_tests");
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

static void test_valid_loops(void) {
    CHECK(analyze("v_loop.suru",
        "vary n as 0\n"
        "repeat while n below 3\n"
        "    show n\n"
        "    set n to n plus 1\n"
        "finish repeat\n", NULL, 0), "basic repeat while valid");

    CHECK(analyze("v_loop_fn.suru",
        "weave count taking limit as Int\n"
        "    vary i as 0\n"
        "    repeat while i below limit\n"
        "        show i\n"
        "        set i to i plus 1\n"
        "    finish repeat\n"
        "finish weave\n"
        "invoke count using 2\n", NULL, 0), "loop in function valid");

    CHECK(analyze("v_nested.suru",
        "vary i as 0\n"
        "repeat while i below 2\n"
        "    vary j as 0\n"
        "    repeat while j below 2\n"
        "        show i times 10 plus j\n"
        "        set j to j plus 1\n"
        "    finish repeat\n"
        "    set i to i plus 1\n"
        "finish repeat\n", NULL, 0), "nested loops valid");

    CHECK(analyze("v_leave.suru",
        "vary n as 5\n"
        "repeat while n above 0\n"
        "    choose\n"
        "        when n is 3\n"
        "            leave repeat\n"
        "    finish choose\n"
        "    show n\n"
        "    set n to n minus 1\n"
        "finish repeat\n", NULL, 0), "leave inside choose valid");

    CHECK(analyze("v_skip.suru",
        "vary n as 0\n"
        "repeat while n below 5\n"
        "    set n to n plus 1\n"
        "    choose\n"
        "        when n is 3\n"
        "            skip repeat\n"
        "    finish choose\n"
        "    show n\n"
        "finish repeat\n", NULL, 0), "skip inside choose valid");

    CHECK(analyze("v_loop_choose.suru",
        "vary n as 0\n"
        "repeat while n below 2\n"
        "    choose\n"
        "        when n is 0\n"
        "            show text{zero}\n"
        "        otherwise\n"
        "            show text{other}\n"
        "    finish choose\n"
        "    set n to n plus 1\n"
        "finish repeat\n", NULL, 0), "loop containing choose valid");

    CHECK(analyze("v_zero_iter.suru",
        "repeat while false\n"
        "    show text{never}\n"
        "finish repeat\n"
        "show text{after}\n", NULL, 0), "zero-iteration loop valid");
}

static void test_invalid_loops(void) {
    CHECK(rejected_with("e_leave_out.suru",
        "leave repeat\n", "outside a loop"), "leave outside loop rejected");

    CHECK(rejected_with("e_skip_out.suru",
        "skip repeat\n", "outside a loop"), "skip outside loop rejected");

    CHECK(rejected_with("e_leave_fn.suru",
        "weave f\n"
        "    leave repeat\n"
        "finish weave\n", "outside a loop"), "leave outside loop in function rejected");

    CHECK(rejected_with("e_cond_int.suru",
        "repeat while 5\n"
        "    show 1\n"
        "finish repeat\n", "must be Bool"), "non-Bool loop condition rejected");

    CHECK(rejected_with("e_cond_text.suru",
        "repeat while text{x}\n"
        "    show 1\n"
        "finish repeat\n", "must be Bool"), "text loop condition rejected");
}

int main(void) {
    make_tmpdir();
    test_valid_loops();
    test_invalid_loops();
    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
