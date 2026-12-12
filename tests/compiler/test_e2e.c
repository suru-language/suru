/*
 * test_e2e.c - End-to-end compiler tests (Milestone 6/9 gate).
 * For each fixture: parse -> analyze -> lower -> verify -> LLVM object
 * -> native link -> execute -> compare stdout.
 * Also checks that invalid programs are rejected with non-zero exit.
 */
/* POSIX popen/pclose are used to capture program output. */
#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#ifndef SURU_COMPILER_BIN
#define SURU_COMPILER_BIN "../../compiler/suru"
#endif

static int failures = 0;
static int checks = 0;

#define CHECK(cond, msg) do { \
    checks++; \
    if (!(cond)) { \
        failures++; \
        fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, (msg)); \
    } \
} while (0)

static char tmpdir[512];
static char suru_bin[1024];

static void make_env(void) {
    snprintf(tmpdir, sizeof(tmpdir), "/tmp/kilo/suru_e2e");
    mkdir("/tmp/kilo", 0755);
    mkdir(tmpdir, 0755);
    /* resolve compiler path relative to this binary's CWD (build/tests) */
    snprintf(suru_bin, sizeof(suru_bin), "%s", SURU_COMPILER_BIN);
}

static const char *write_fixture(const char *name, const char *content) {
    static char path[1024];
    snprintf(path, sizeof(path), "%s/%s", tmpdir, name);
    FILE *f = fopen(path, "w");
    if (!f) { perror("fixture"); exit(1); }
    fputs(content, f);
    fclose(f);
    return path;
}

/* Run a command; returns exit code. Output captured when out != NULL. */
static int run_cmd(const char *cmd, char *out, size_t out_cap) {
    if (out) {
        FILE *p = popen(cmd, "r");
        if (!p) return -1;
        size_t n = fread(out, 1, out_cap - 1, p);
        out[n] = '\0';
        int rc = pclose(p);
        return rc;
    }
    return system(cmd);
}

/* Build+run a program; returns 0 on success and fills output. */
static int build_and_run(const char *name, const char *content,
                         char *out, size_t out_cap) {
    const char *src = write_fixture(name, content);
    char exe[1024];
    snprintf(exe, sizeof(exe), "%s/%s.exe", tmpdir, name);
    remove(exe);

    char cmd[4096];
    snprintf(cmd, sizeof(cmd), "%s build '%s' -o '%s' 2>/dev/null",
             suru_bin, src, exe);
    int rc = run_cmd(cmd, NULL, 0);
    if (rc != 0) return 1;

    snprintf(cmd, sizeof(cmd), "'%s' 2>/dev/null", exe);
    rc = run_cmd(cmd, out, out_cap);
    return rc != 0;
}

/* Build then run, capturing combined stdout+stderr; returns the raw
 * process status (nonzero means the program failed at runtime). */
static int build_and_run_status(const char *name, const char *content,
                                char *out, size_t out_cap) {
    const char *src = write_fixture(name, content);
    char exe[1024];
    snprintf(exe, sizeof(exe), "%s/%s.exe", tmpdir, name);
    remove(exe);
    char cmd[4096];
    snprintf(cmd, sizeof(cmd), "%s build '%s' -o '%s' 2>/dev/null",
             suru_bin, src, exe);
    if (run_cmd(cmd, NULL, 0) != 0) return -1;
    snprintf(cmd, sizeof(cmd), "'%s' 2>&1", exe);
    return run_cmd(cmd, out, out_cap);
}

/* Expect a program to FAIL to build (invalid). */
static int expect_build_failure(const char *name, const char *content) {
    const char *src = write_fixture(name, content);
    char exe[1024];
    snprintf(exe, sizeof(exe), "%s/%s.exe", tmpdir, name);
    remove(exe);
    char cmd[4096];
    snprintf(cmd, sizeof(cmd), "%s build '%s' -o '%s' >/dev/null 2>&1",
             suru_bin, src, exe);
    return run_cmd(cmd, NULL, 0) != 0;
}

#define WRAP_MAIN(body) body

static void test_valid_programs(void) {
    char out[2048];
    int rc;

    rc = build_and_run("hello", WRAP_MAIN("    show text{Hello, SURU!}\n"),
                       out, sizeof(out));
    CHECK(rc == 0, "hello builds+runs");
    CHECK(strcmp(out, "Hello, SURU!\n") == 0, "hello output");

    rc = build_and_run("arith", WRAP_MAIN(
        "    hold a as 10\n"
        "    vary b as 20\n"
        "    set b to b plus a\n"
        "    hold total as a times b\n"
        "    show total\n"), out, sizeof(out));
    CHECK(rc == 0, "arith builds+runs");
    CHECK(strcmp(out, "300\n") == 0, "arith output 300");

    rc = build_and_run("divmod", WRAP_MAIN(
        "    show 10 divided by 3\n"
        "    show 10 remainder of 3\n"
        "    show minus 7\n"), out, sizeof(out));
    CHECK(rc == 0, "div/mod/neg builds+runs");
    CHECK(strcmp(out, "3\n1\n-7\n") == 0, "div/mod/neg output");

    rc = build_and_run("cond", WRAP_MAIN(
        "    hold age as 25\n"
        "    choose\n"
        "        when age above 18\n"
        "            show text{Adult}\n"
        "        otherwise\n"
        "            show text{Minor}\n"
        "    finish choose\n"
        "    hold age2 as 15\n"
        "    choose\n"
        "        when age2 above 18\n"
        "            show text{Adult2}\n"
        "        otherwise\n"
        "            show text{Minor2}\n"
        "    finish choose\n"), out, sizeof(out));
    CHECK(rc == 0, "cond builds+runs");
    CHECK(strcmp(out, "Adult\nMinor2\n") == 0, "cond both branches taken");

    rc = build_and_run("fns",
        "weave helper\n"
        "    show text{helper ran}\n"
        "finish weave\n"
        WRAP_MAIN("    invoke helper using\n"), out, sizeof(out));
    CHECK(rc == 0, "functions build+run");
    CHECK(strcmp(out, "helper ran\n") == 0, "function output");

    rc = build_and_run("types", WRAP_MAIN(
        "    hold a as true\n"
        "    hold b as not a\n"
        "    show b\n"
        "    hold t as text{x}\n"
        "    show t is text{x}\n"
        "    show 5 at least 5\n"), out, sizeof(out));
    CHECK(rc == 0, "bool/text/ops build+run");
    CHECK(strcmp(out, "false\ntrue\ntrue\n") == 0, "bool/text/ops output");
}

static void test_invalid_programs(void) {
    CHECK(expect_build_failure("inv_undef.suru", WRAP_MAIN(
        "    show nope\n")), "undefined variable rejected at build");

    CHECK(expect_build_failure("inv_imm.suru", WRAP_MAIN(
        "    hold x as 1\n"
        "    set x to 2\n")), "immutable assignment rejected at build");

    CHECK(expect_build_failure("inv_type.suru", WRAP_MAIN(
        "    hold x as text{a} plus 1\n")), "type error rejected at build");

    CHECK(expect_build_failure("inv_syntax.suru", WRAP_MAIN(
        "    show 1 show 2\n")), "syntax error rejected at build");

    CHECK(expect_build_failure("inv_fnret.suru",
        "weave f taking a as Int gives Int\n"
        "    show a\n"
        "finish weave\n"
        "show invoke f using 1\n"),
        "missing return path rejected at build");

    CHECK(expect_build_failure("inv_loopctl.suru", WRAP_MAIN(
        "leave repeat\n")),
        "leave outside loop rejected at build");

    CHECK(expect_build_failure("inv_call.suru", WRAP_MAIN(
        "    invoke ghost using\n")), "unknown function rejected at build");
}


static void test_list_programs(void) {
    char out[2048];
    int rc;

    rc = build_and_run("lists", 
        "hold xs as list{80, 90, 75}\n"
        "show xs\n"
        "show xs at 0\n"
        "show xs at 2\n"
        "show invoke length using xs\n", out, sizeof(out));
    CHECK(rc == 0, "lists build+run");
    CHECK(strcmp(out, "list{80, 90, 75}\n80\n75\n3\n") == 0, "lists output");

    rc = build_and_run("list_types",
        "show list{text{a}, text{b}}\n"
        "show list{true, false}\n"
        "hold xs as list{1, 2}\n"
        "vary ys as xs\n"
        "set ys to list{3}\n"
        "show ys\n", out, sizeof(out));
    CHECK(rc == 0, "list types/rebinding build+run");
    CHECK(strcmp(out, "list{text{a}, text{b}}\nlist{true, false}\nlist{3}\n") == 0,
          "list types output");

    rc = build_and_run("each",
        "hold xs as list{10, 20, 30}\n"
        "repeat each x in xs\n"
        "    show x\n"
        "finish repeat\n"
        "repeat each x in xs\n"
        "    choose\n"
        "        when x is 20\n"
        "            skip repeat\n"
        "    finish choose\n"
        "    show x\n"
        "finish repeat\n"
        "repeat each x in xs\n"
        "    choose\n"
        "        when x is 20\n"
        "            leave repeat\n"
        "    finish choose\n"
        "    show x\n"
        "finish repeat\n", out, sizeof(out));
    CHECK(rc == 0, "repeat each build+run");
    CHECK(strcmp(out, "10\n20\n30\n10\n30\n10\n") == 0,
          "repeat each output (skip/leave correct)");

    rc = build_and_run("each_nested",
        "hold xs as list{1, 2}\n"
        "repeat each a in xs\n"
        "    repeat each b in xs\n"
        "        show a times 10 plus b\n"
        "    finish repeat\n"
        "finish repeat\n", out, sizeof(out));
    CHECK(rc == 0, "nested each build+run");
    CHECK(strcmp(out, "11\n12\n21\n22\n") == 0, "nested each output");

    /* defined runtime bounds error (positive out of range) */
    rc = build_and_run_status("bounds",
        "hold xs as list{1, 2, 3}\n"
        "show xs at 5\n", out, sizeof(out));
    CHECK(rc != 0, "out-of-range index exits nonzero");
    CHECK(strstr(out, "out of range") != NULL, "out-of-range message");
    CHECK(strstr(out, "5") != NULL, "out-of-range names the index");

    /* defined runtime bounds error (negative) */
    rc = build_and_run_status("negbounds",
        "hold xs as list{1, 2, 3}\n"
        "show xs at (0 minus 1)\n", out, sizeof(out));
    CHECK(rc != 0, "negative index exits nonzero");
    CHECK(strstr(out, "out of range") != NULL, "negative index message");
}

static void test_nested_calls(void) {
    char out[2048];
    int rc;

    rc = build_and_run("nestcalls",
        "weave add taking a as Int, b as Int gives Int\n"
        "    give a plus b\n"
        "finish weave\n"
        "weave mul taking a as Int, b as Int gives Int\n"
        "    give a times b\n"
        "finish weave\n"
        "weave inc taking n as Int gives Int\n"
        "    give n plus 1\n"
        "finish weave\n"
        "show invoke add using (invoke mul using 2, 3), 4\n"
        "show invoke inc using invoke inc using 1\n", out, sizeof(out));
    CHECK(rc == 0, "nested calls build+run");
    CHECK(strcmp(out, "10\n3\n") == 0, "nested calls output");

    CHECK(expect_build_failure("nestcalls_bad.suru",
        "weave add taking a as Int, b as Int gives Int\n"
        "    give a plus b\n"
        "finish weave\n"
        "show invoke add using invoke add using 1, 2, 3\n"),
        "unparenthesized nested call with comma rejected");

    /* list element call needs parentheses for multi-argument calls */
    rc = build_and_run("listcall",
        "weave inc taking n as Int gives Int\n"
        "    give n plus 1\n"
        "finish weave\n"
        "show list{(invoke inc using 1), (invoke inc using 2)}\n",
        out, sizeof(out));
    CHECK(rc == 0, "parenthesized calls in list build+run");
    CHECK(strcmp(out, "list{2, 3}\n") == 0, "parenthesized calls in list output");

    CHECK(expect_build_failure("listcall_bad.suru",
        "weave inc taking n as Int gives Int\n"
        "    give n plus 1\n"
        "finish weave\n"
        "show list{invoke inc using 1, 2}\n"),
        "unparenthesized multi-arg call in list rejected");
}

int main(void) {
    make_env();
    test_valid_programs();
    test_invalid_programs();
    test_list_programs();
    test_nested_calls();
    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
