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
static int expect_build_failure(const char *name, const char *content) {    const char *src = write_fixture(name, content);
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
        "weave sum taking a as Int, b as Int gives Int\n"
        "    give a plus b\n"
        "finish weave\n"
        "weave mul taking a as Int, b as Int gives Int\n"
        "    give a times b\n"
        "finish weave\n"
        "weave inc taking n as Int gives Int\n"
        "    give n plus 1\n"
        "finish weave\n"
        "show invoke sum using (invoke mul using 2, 3), 4\n"
        "show invoke inc using invoke inc using 1\n", out, sizeof(out));
    CHECK(rc == 0, "nested calls build+run");
    CHECK(strcmp(out, "10\n3\n") == 0, "nested calls output");

    CHECK(expect_build_failure("nestcalls_bad.suru",
        "weave sum taking a as Int, b as Int gives Int\n"
        "    give a plus b\n"
        "finish weave\n"
        "show invoke sum using invoke sum using 1, 2, 3\n"),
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


static void test_collection_native(void) {
    char out[4096];
    int rc;

    rc = build_and_run("c_empty",
        "vary xs as empty List of Int\n"
        "show xs\n"
        "invoke append using xs, 1\n"
        "show xs\n"
        "show invoke length using xs\n", out, sizeof(out));
    CHECK(rc == 0, "empty list build+run");
    CHECK(strcmp(out, "list{}\nlist{1}\n1\n") == 0, "empty list output");

    rc = build_and_run("c_empty_map",
        "vary m as empty Map of Text to Int\n"
        "show m\n"
        "invoke insert using m, text{a}, 1\n"
        "show m\n", out, sizeof(out));
    CHECK(rc == 0, "empty map build+run");
    CHECK(strcmp(out, "map{}\nmap{text{a} to 1}\n") == 0, "empty map output");

    rc = build_and_run("c_mutate",
        "vary xs as list{1, 2}\n"
        "vary ys as xs\n"
        "invoke append using xs, 3\n"
        "show ys\n"
        "show xs\n"
        "invoke replace using xs, 0, 9\n"
        "invoke remove using xs, 2\n"
        "show xs\n", out, sizeof(out));
    CHECK(rc == 0, "mutation build+run");
    CHECK(strcmp(out, "list{1, 2}\nlist{1, 2, 3}\nlist{9, 2}\n") == 0,
          "mutation + copy-on-write value semantics");

    rc = build_and_run("c_map",
        "vary m as empty Map of Text to Int\n"
        "invoke insert using m, text{a}, 1\n"
        "invoke insert using m, text{b}, 2\n"
        "show m\n"
        "show invoke get using m, text{a}\n"
        "show invoke contains using m, text{b}\n"
        "show invoke contains using m, text{c}\n"
        "show invoke length using m\n", out, sizeof(out));
    CHECK(rc == 0, "map build+run");
    CHECK(strcmp(out,
        "map{text{a} to 1, text{b} to 2}\n1\ntrue\nfalse\n2\n") == 0,
        "map output");

    rc = build_and_run("c_map_int",
        "hold m as map{1 to text{one}, 2 to text{two}}\n"
        "show m\n"
        "show invoke get using m, 2\n", out, sizeof(out));
    CHECK(rc == 0, "int-key map build+run");
    CHECK(strcmp(out, "map{1 to text{one}, 2 to text{two}}\ntwo\n") == 0,
          "int-key map output");

    /* mutation during iteration must not disturb the snapshot */
    rc = build_and_run("c_snapshot",
        "vary xs as list{1, 2, 3}\n"
        "repeat each x in xs\n"
        "    show x\n"
        "    invoke append using xs, x times 10\n"
        "finish repeat\n"
        "show xs\n", out, sizeof(out));
    CHECK(rc == 0, "snapshot iteration build+run");
    CHECK(strcmp(out, "1\n2\n3\nlist{1, 2, 3, 10, 20, 30}\n") == 0,
          "snapshot iteration output");

    /* defined runtime errors */
    rc = build_and_run_status("c_missing_key",
        "hold m as map{1 to 2}\n"
        "show invoke get using m, 9\n", out, sizeof(out));
    CHECK(rc != 0, "missing map key exits nonzero");
    CHECK(strstr(out, "missing map key") != NULL, "missing key message");

    rc = build_and_run_status("c_dup_key",
        "vary m as empty Map of Int to Int\n"
        "invoke insert using m, 1, 2\n"
        "invoke insert using m, 1, 3\n", out, sizeof(out));
    CHECK(rc != 0, "duplicate insert exits nonzero");
    CHECK(strstr(out, "duplicate map key") != NULL, "duplicate key message");

    rc = build_and_run_status("c_dup_literal",
        "hold m as map{1 to 2, 1 to 3}\n", out, sizeof(out));
    CHECK(rc != 0, "duplicate literal key exits nonzero");
    CHECK(strstr(out, "duplicate map key") != NULL, "literal duplicate message");

    rc = build_and_run_status("c_replace_missing",
        "vary m as empty Map of Int to Int\n"
        "invoke replace using m, 1, 2\n", out, sizeof(out));
    CHECK(rc != 0, "replace missing key exits nonzero");
    CHECK(strstr(out, "missing map key") != NULL, "replace missing message");

    /* COW through a function parameter leaves the caller unchanged */
    rc = build_and_run("c_fn_cow",
        "weave grew taking xs as List of Int gives Int\n"
        "    vary local as xs\n"
        "    invoke append using local, 99\n"
        "    give invoke length using local\n"
        "finish weave\n"
        "hold xs as list{1}\n"
        "show invoke grew using xs\n"
        "show xs\n", out, sizeof(out));
    CHECK(rc == 0, "function COW build+run");
    CHECK(strcmp(out, "2\nlist{1}\n") == 0,
          "function-local mutation does not change the caller");
}


static void test_collection05_native(void) {
    char out[8192];
    int rc;

    rc = build_and_run("c_set",
        "vary s as empty Set of Int\n"
        "invoke add using s, 3\n"
        "invoke add using s, 1\n"
        "invoke add using s, 3\n"
        "show s\n"
        "show invoke length using s\n"
        "show invoke contains using s, 1\n"
        "show invoke contains using s, 9\n"
        "invoke discard using s, 3\n"
        "show s\n", out, sizeof(out));
    CHECK(rc == 0, "set build+run");
    CHECK(strcmp(out, "set{3, 1}\n2\ntrue\nfalse\nset{1}\n") == 0, "set output");

    rc = build_and_run("c_set_eq",
        "hold a as set{1, 2}\n"
        "hold b as set{2, 1}\n"
        "show a is b\n"
        "hold c as set{1, 3}\n"
        "show a is c\n", out, sizeof(out));
    CHECK(rc == 0, "set equality build+run");
    CHECK(strcmp(out, "true\nfalse\n") == 0, "set equality unordered");

    rc = build_and_run("c_nested",
        "hold xs as list{list{1, 2}, list{3}}\n"
        "show xs\n"
        "show xs at 0 at 1\n"
        "hold ys as list{list{1, 2}, list{3}}\n"
        "show xs is ys\n"
        "hold m as map{text{k} to list{9}}\n"
        "show m\n"
        "show invoke get using m, text{k}\n", out, sizeof(out));
    CHECK(rc == 0, "nested build+run");
    CHECK(strcmp(out,
        "list{list{1, 2}, list{3}}\n2\ntrue\n"
        "map{text{k} to list{9}}\nlist{9}\n") == 0, "nested output");

    rc = build_and_run("c_map_iter",
        "hold m as map{text{a} to 1, text{b} to 2}\n"
        "repeat each k in m\n"
        "    show k\n"
        "    show invoke get using m, k\n"
        "finish repeat\n"
        "hold s as set{10, 20}\n"
        "repeat each e in s\n    show e\nfinish repeat\n", out, sizeof(out));
    CHECK(rc == 0, "map/set iteration build+run");
    CHECK(strcmp(out, "a\n1\nb\n2\n10\n20\n") == 0, "map/set iteration output");

    rc = build_and_run("c_text",
        "show invoke join using text{a}, text{b}, text{c}\n"
        "hold n as 7\n"
        "show invoke text_of using n\n"
        "show invoke text_of using false\n"
        "show invoke length using text{caf\u00e9}\n"
        "vary m as empty Map of Text to Int\n"
        "hold k as invoke join using text{k}, invoke text_of using 1\n"
        "invoke insert using m, k, 42\n"
        "show invoke get using m, text{k1}\n", out, sizeof(out));
    CHECK(rc == 0, "text build+run");
    CHECK(strcmp(out, "abc\n7\nfalse\n4\n42\n") == 0, "text output");

    /* nested mutation with copy-on-write keeps aliases intact */
    rc = build_and_run("c_nested_cow",
        "vary xs as list{list{1}}\n"
        "vary ys as xs\n"
        "invoke append using xs, list{2}\n"
        "show ys\n"
        "show xs\n", out, sizeof(out));
    CHECK(rc == 0, "nested COW build+run");
    CHECK(strcmp(out, "list{list{1}}\nlist{list{1}, list{2}}\n") == 0,
          "nested COW value semantics");
}

static void test_collection06_native(void) {
    char out[8192];
    int rc;

    rc = build_and_run("c_set_algebra",
        "hold a as set{1, 2, 3}\n"
        "hold b as set{3, 4, 5}\n"
        "show invoke union using a, b\n"
        "show invoke intersection using a, b\n"
        "show invoke difference using a, b\n"
        "show a\n"
        "show b\n", out, sizeof(out));
    CHECK(rc == 0, "set algebra build+run");
    CHECK(strcmp(out,
        "set{1, 2, 3, 4, 5}\nset{3}\nset{1, 2}\nset{1, 2, 3}\nset{3, 4, 5}\n") == 0,
        "set algebra output and operands unchanged");

    rc = build_and_run("c_text_access",
        "hold t as text{café}\n"
        "show invoke at using t, 1\n"
        "vary parts as empty List of Text\n"
        "invoke append using parts, text{ab}\n"
        "invoke append using parts, invoke text_of using 7\n"
        "show invoke gather using parts\n", out, sizeof(out));
    CHECK(rc == 0, "text at/gather build+run");
    CHECK(strcmp(out, "a\nab7\n") == 0, "text at/gather output");

    rc = build_and_run("c_sorted",
        "hold s as set{3, 1, 2}\n"
        "show invoke sorted using s\n"
        "show s\n"
        "hold m as map{text{b} to 2, text{a} to 1}\n"
        "show invoke sorted_keys using m\n"
        "show m\n", out, sizeof(out));
    CHECK(rc == 0, "sorted views build+run");
    CHECK(strcmp(out,
        "list{1, 2, 3}\nset{3, 1, 2}\nlist{text{a}, text{b}}\n"
        "map{text{b} to 2, text{a} to 1}\n") == 0,
        "sorted views output and source unchanged");

    rc = build_and_run_status("c_text_at_bad",
        "show invoke at using text{ab}, 2\n", out, sizeof(out));
    CHECK(rc != 0, "out-of-range text at exits nonzero");
    CHECK(strstr(out, "out of range") != NULL, "text at range message");
}

static void test_process_builtins_native(void) {
    char out[4096];
    int rc;

    /* argument_count excludes the program path; argument is 0-based */
    rc = build_and_run("p_count0",
        "show invoke argument_count using\n", out, sizeof(out));
    CHECK(rc == 0, "argument_count with no argv builds+runs");
    CHECK(strcmp(out, "0\n") == 0, "argument_count is 0 with no user args");

    /* file_exists: existing and missing paths (absolute temp path) */
    write_fixture("p_marker", "x\n");
    char marker_path[768];
    snprintf(marker_path, sizeof(marker_path), "%s/p_marker", tmpdir);
    char missing_path[768];
    snprintf(missing_path, sizeof(missing_path), "%s/no_such_marker", tmpdir);
    char exists_src[2048];
    snprintf(exists_src, sizeof(exists_src),
        "show invoke file_exists using text{%s}\n"
        "show invoke file_exists using text{%s}\n",
        marker_path, missing_path);
    rc = build_and_run("p_exists", exists_src, out, sizeof(out));
    CHECK(rc == 0, "file_exists builds+runs");
    CHECK(strcmp(out, "true\nfalse\n") == 0, "file_exists true/false");

    /* fail_with: exit code, stderr message, stdout flushed before exit */
    const char *src = write_fixture("p_fail.suru",
        "show text{before}\n"
        "invoke fail_with using 7, text{boom}\n"
        "show text{after}\n");
    char exe[1024];
    snprintf(exe, sizeof(exe), "%s/p_fail.exe", tmpdir);
    remove(exe);
    char cmd[4096];
    snprintf(cmd, sizeof(cmd), "%s build '%s' -o '%s' 2>/dev/null",
             suru_bin, src, exe);
    CHECK(run_cmd(cmd, NULL, 0) == 0, "fail_with program builds");
    snprintf(cmd, sizeof(cmd), "'%s' > '%s/p_fail.out' 2> '%s/p_fail.err'",
             exe, tmpdir, tmpdir);
    int status = system(cmd);
    CHECK(status != -1, "fail_with program runs");
    int code = (status != -1) ? (int)((status >> 8) & 0xff) : -1;
    CHECK(code == 7, "fail_with exits with the given code");

    char stdout_buf[256] = {0}, stderr_buf[256] = {0};
    char path[1024];
    snprintf(path, sizeof(path), "%s/p_fail.out", tmpdir);
    FILE *f = fopen(path, "rb");
    if (f) { size_t n = fread(stdout_buf, 1, sizeof(stdout_buf) - 1, f); stdout_buf[n] = '\0'; fclose(f); }
    snprintf(path, sizeof(path), "%s/p_fail.err", tmpdir);
    f = fopen(path, "rb");
    if (f) { size_t n = fread(stderr_buf, 1, sizeof(stderr_buf) - 1, f); stderr_buf[n] = '\0'; fclose(f); }
    CHECK(strcmp(stdout_buf, "before\n") == 0, "stdout flushed before fail_with exit");
    CHECK(strcmp(stderr_buf, "boom\n") == 0, "fail_with writes message + newline to stderr");

    /* argument out of range is a defined runtime error */
    rc = build_and_run_status("p_arg_oob",
        "show invoke argument using 0\n", out, sizeof(out));
    CHECK(rc != 0, "argument out of range exits nonzero");
    CHECK(strstr(out, "out of range") != NULL, "argument out of range message");

    /* user arguments are passed through to main */
    src = write_fixture("p_arg1.suru",
        "show invoke argument_count using\n"
        "show invoke argument using 0\n");
    snprintf(exe, sizeof(exe), "%s/p_arg1.exe", tmpdir);
    remove(exe);
    snprintf(cmd, sizeof(cmd), "%s build '%s' -o '%s' 2>/dev/null",
             suru_bin, src, exe);
    CHECK(run_cmd(cmd, NULL, 0) == 0, "argv program builds");
    snprintf(cmd, sizeof(cmd), "'%s' hello 'two words'", exe);
    out[0] = '\0';
    rc = run_cmd(cmd, out, sizeof(out));
    CHECK(rc != -1, "argv program runs");
    CHECK(strcmp(out, "2\nhello\n") == 0, "argument_count and argument see user args");
}

int main(void) {
    make_env();
    test_valid_programs();
    test_invalid_programs();
    test_list_programs();
    test_nested_calls();
    test_collection_native();
    test_collection05_native();
    test_collection06_native();
    test_process_builtins_native();
    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
