/*
 * test_globals.c - SURU 0.7 global storage regressions.
 *
 * Verifies that top-level bindings have program-scope storage shared by
 * nested function calls: scalars, lists, maps, sets, nested values,
 * copy-on-write, replacement, init-before-use trapping, and immutability.
 * Every case is compiled and run at -O0 and -O1 with identical expectations.
 */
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
    if (!(cond)) { failures++; \
        fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, (msg)); } \
} while (0)

static const char *suru_bin = SURU_COMPILER_BIN;
static char tmpdir[512];

static void make_env(void) {
    snprintf(tmpdir, sizeof(tmpdir), "/tmp/kilo/suru_globals");
    mkdir("/tmp/kilo", 0755);
    mkdir(tmpdir, 0755);
}

static const char *write_src(const char *name, const char *content) {
    static char path[1024];
    snprintf(path, sizeof(path), "%s/%s.suru", tmpdir, name);
    FILE *f = fopen(path, "w");
    if (!f) { perror("src"); exit(1); }
    fputs(content, f);
    fclose(f);
    return path;
}

static int capture(const char *cmd, char *out, size_t cap) {
    FILE *p = popen(cmd, "r");
    if (!p) return -1;
    if (out && cap > 0) {
        size_t n = fread(out, 1, cap - 1, p);
        out[n] = '\0';
    } else {
        char sink[512];
        while (fread(sink, 1, sizeof(sink), p) > 0) { }
    }
    return pclose(p);
}

/* Compile at a level and run; returns nonzero on build failure. */
static int build_run_level(const char *tag, const char *name,
                           const char *content, int level,
                           char *out, size_t cap) {
    const char *src = write_src(name, content);
    char exe[1024], cmd[4096];
    snprintf(exe, sizeof(exe), "%s/%s_%s.exe", tmpdir, name, tag);
    remove(exe);
    snprintf(cmd, sizeof(cmd), "%s build '%s' -o '%s' -O%d 2>/dev/null",
             suru_bin, src, exe, level);
    if (capture(cmd, NULL, 0) != 0) return -1;
    snprintf(cmd, sizeof(cmd), "'%s' 2>&1", exe);
    return capture(cmd, out, cap) == 0 ? 0 : 1;
}

/* Run a valid program at -O0 and -O1 and require identical expected stdout. */
static void expect_output(const char *name, const char *content,
                          const char *expected) {
    char o0[4096] = {0}, o1[4096] = {0};
    int r0 = build_run_level("o0", name, content, 0, o0, sizeof(o0));
    int r1 = build_run_level("o1", name, content, 1, o1, sizeof(o1));
    CHECK(r0 == 0, name);
    CHECK(r1 == 0, name);
    if (r0 == 0) CHECK(strcmp(o0, expected) == 0, name);
    if (r1 == 0) CHECK(strcmp(o1, expected) == 0, name);
    CHECK(strcmp(o0, o1) == 0, "O0/O1 identical (globals)");
}

static void test_scalars(void) {
    expect_output("g_int",
        "vary counter as 0\n"
        "weave increase\n    set counter to counter plus 1\nfinish weave\n"
        "invoke increase\ninvoke increase\nshow counter\n", "2\n");

    expect_output("g_nested",
        "vary total as 0\n"
        "weave third\n    set total to total plus 1\nfinish weave\n"
        "weave second\n    invoke third\nfinish weave\n"
        "weave first\n    invoke second\nfinish weave\n"
        "invoke first\ninvoke first\nshow total\n", "2\n");

    expect_output("g_text",
        "hold label as text{start}\n"
        "vary log as text{}\n"
        "weave note_it\n    set log to invoke join using log, label\nfinish weave\n"
        "invoke note_it\ninvoke note_it\nshow log\n", "startstart\n");

    expect_output("g_bool",
        "vary flag as false\n"
        "weave flip\n    set flag to not flag\nfinish weave\n"
        "invoke flip\nshow flag\ninvoke flip\ninvoke flip\nshow flag\n",
        "true\ntrue\n");

    expect_output("g_multi_fn",
        "vary n as 0\n"
        "weave a\n    set n to n plus 1\nfinish weave\n"
        "weave b\n    set n to n plus 10\nfinish weave\n"
        "invoke a\ninvoke b\ninvoke a\nshow n\n", "12\n");
}

static void test_collections(void) {
    expect_output("g_list_append",
        "vary values as list{10}\n"
        "weave add_value\n    invoke append using values, 20\nfinish weave\n"
        "invoke add_value\nshow values\n", "list{10, 20}\n");

    expect_output("g_list_replace",
        "vary values as list{1, 2, 3}\n"
        "weave bump\n    invoke replace using values, 1, 9\nfinish weave\n"
        "invoke bump\nshow values\n", "list{1, 9, 3}\n");

    expect_output("g_list_remove",
        "vary values as list{1, 2, 3}\n"
        "weave drop\n    invoke remove using values, 0\nfinish weave\n"
        "invoke drop\nshow values\n", "list{2, 3}\n");

    expect_output("g_map",
        "vary ages as map{text{a} to 1}\n"
        "weave add_age taking k as Text, v as Int\n"
        "    invoke insert using ages, k, v\nfinish weave\n"
        "invoke add_age using text{b}, 2\n"
        "invoke replace using ages, text{a}, 7\n"
        "show ages\n", "map{text{a} to 7, text{b} to 2}\n");

    expect_output("g_map_remove",
        "vary ages as map{text{a} to 1, text{b} to 2}\n"
        "weave drop taking k as Text\n    invoke remove using ages, k\nfinish weave\n"
        "invoke drop using text{a}\nshow ages\n", "map{text{b} to 2}\n");

    expect_output("g_set",
        "vary tags as set{text{x}}\n"
        "weave add_tag taking t as Text\n    invoke add using tags, t\nfinish weave\n"
        "invoke add_tag using text{y}\ninvoke add_tag using text{x}\n"
        "show tags\n", "set{text{x}, text{y}}\n");

    expect_output("g_set_discard",
        "vary tags as set{1, 2, 3}\n"
        "weave drop\n    invoke discard using tags, 2\nfinish weave\n"
        "invoke drop\nshow tags\n", "set{1, 3}\n");

    expect_output("g_nested",
        "vary grid as list{list{1, 2}}\n"
        "weave grow\n    invoke append using grid, list{3, 4}\nfinish weave\n"
        "invoke grow\nshow grid\n", "list{list{1, 2}, list{3, 4}}\n");

    /* Aliasing: holding a reference to the global and mutating through it. */
    expect_output("g_alias",
        "vary base as list{1}\n"
        "weave grow\n    hold alias as base\n"
        "    invoke append using base, 2\n"
        "    show alias\nfinish weave\n"
        "invoke grow\nshow base\n", "list{1}\nlist{1, 2}\n");
}

static void test_lifetime(void) {
    /* Replacing a reference global must release the previous value; a leak or
     * double release would trip the runtime's live-allocation check. */
    expect_output("g_replace_text",
        "vary msg as text{a}\n"
        "weave set_it taking t as Text\n    set msg to t\nfinish weave\n"
        "invoke set_it using text{one}\n"
        "invoke set_it using text{two}\n"
        "show msg\n", "two\n");

    expect_output("g_replace_list",
        "vary items as list{1}\n"
        "weave swap\n    set items to list{9, 8}\nfinish weave\n"
        "invoke swap\nshow items\n", "list{9, 8}\n");
}

static void test_negative(void) {
    char out[4096];
    /* Mutating a hold global is a compile error. */
    int r = build_run_level("o0", "g_hold_mut",
        "hold n as 1\nweave bad\n    set n to 2\nfinish weave\n"
        "invoke bad\nshow n\n", 0, out, sizeof(out));
    CHECK(r != 0, "hold global mutation rejected");

    /* Unknown assignment target. */
    r = build_run_level("o0", "g_bad_assign",
        "weave bad\n    set missing to 1\nfinish weave\ninvoke bad\n", 0,
        out, sizeof(out));
    CHECK(r != 0, "assignment to unknown global rejected");

    /* Use before initialization traps at runtime with a defined message. */
    r = build_run_level("o0", "g_before_init",
        "weave early\n    show total\nfinish weave\n"
        "invoke early\nvary total as 0\n", 0, out, sizeof(out));
    CHECK(r == 1, "use before init exits nonzero");
    CHECK(strstr(out, "used before initialization") != NULL,
          "use before init diagnostic");

    r = build_run_level("o1", "g_before_init_o1",
        "weave early\n    show total\nfinish weave\n"
        "invoke early\nvary total as 0\n", 1, out, sizeof(out));
    CHECK(r == 1, "use before init traps at -O1 too");
}

int main(void) {
    make_env();
    test_scalars();
    test_collections();
    test_lifetime();
    test_negative();
    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
