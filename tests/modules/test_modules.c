/*
 * test_modules.c - SURU 0.8 module/import regressions.
 *
 * Verifies `use`/`share` module semantics end to end: shared functions and
 * globals, private-by-default visibility, import errors, duplicate imports,
 * cycles, single-file compatibility, and module initialization order.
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
    snprintf(tmpdir, sizeof(tmpdir), "/tmp/kilo/suru_modules");
    mkdir("/tmp/kilo", 0755);
    mkdir(tmpdir, 0755);
}

static const char *write_src(const char *name, const char *content) {
    static char path[1024];
    snprintf(path, sizeof(path), "%s/%s", tmpdir, name);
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

static int build_run(const char *tag, const char *file,
                     char *out, size_t cap) {
    char exe[1024], cmd[4096];
    snprintf(exe, sizeof(exe), "%s/%s.exe", tmpdir, tag);
    remove(exe);
    snprintf(cmd, sizeof(cmd), "%s build '%s' -o '%s' 2>/dev/null",
             suru_bin, file, exe);
    if (capture(cmd, NULL, 0) != 0) return -1;
    snprintf(cmd, sizeof(cmd), "'%s' 2>&1", exe);
    return capture(cmd, out, cap);
}

/* Check error output contains a substring. */
static int check_error(const char *file, const char *needle) {
    char out[4096] = {0};
    char cmd[2048];
    snprintf(cmd, sizeof(cmd), "%s check '%s' 2>&1", suru_bin, file);
    capture(cmd, out, sizeof(out));
    return strstr(out, needle) != NULL;
}

static void test_shared_functions(void) {
    write_src("modlib.suru",
        "share weave double taking n as Int gives Int\n"
        "    give n times 2\n"
        "finish weave\n");
    char out[4096] = {0};
    int rc = build_run("m_shared_fn",
        write_src("m_main.suru",
            "use modlib\n"
            "vary n as 5\n"
            "show invoke modlib.double using n\n"),
        out, sizeof(out));
    CHECK(rc == 0, "shared function import builds+runs");
    CHECK(strcmp(out, "10\n") == 0, "shared function output");
}

static void test_shared_globals(void) {
    write_src("counter_mod.suru",
        "share vary hits as 0\n"
        "share weave bump\n"
        "    set hits to hits plus 1\n"
        "finish weave\n");
    char out[4096] = {0};
    int rc = build_run("m_shared_glob",
        write_src("m_glob_main.suru",
            "use counter_mod\n"
            "invoke counter_mod.bump\n"
            "invoke counter_mod.bump\n"
            "show counter_mod.hits\n"),
        out, sizeof(out));
    CHECK(rc == 0, "shared global import builds+runs");
    CHECK(strcmp(out, "2\n") == 0, "shared global mutations visible");
}

static void test_private_by_default(void) {
    write_src("privmod.suru",
        "weave secret gives Int\n    give 1\nfinish weave\n"
        "share weave open_fn gives Int\n    give 2\nfinish weave\n");
    CHECK(check_error(write_src("priv_main.suru",
            "use privmod\nshow invoke privmod.secret\n"),
        "is not shared by module"),
        "private function rejected");
    char out[4096] = {0};
    int rc = build_run("m_private_ok",
        write_src("priv_ok.suru",
            "use privmod\nshow invoke privmod.open_fn\n"),
        out, sizeof(out));
    CHECK(rc == 0, "shared sibling in same module works");
}

static void test_import_errors(void) {
    CHECK(check_error(write_src("m_missing.suru", "use nonexistent_mod\n"),
        "cannot open module"), "missing module rejected");
    write_src("dupmod.suru", "share weave f gives Int\n    give 1\nfinish weave\n");
    CHECK(check_error(write_src("m_dup.suru",
            "use dupmod\nuse dupmod\n"),
        "duplicate import"), "duplicate import rejected");
    CHECK(check_error(write_src("m_unimported.suru",
            "show invoke dupmod.f\n"),
        "unknown module"), "unimported module reference rejected");
    CHECK(check_error(write_src("m_after_code.suru",
            "vary x as 1\nuse dupmod\n"),
        "'use' declarations must appear before"), "late use rejected");
}

static void test_import_cycle(void) {
    write_src("cyc_a.suru", "use cyc_b\nvary a as 1\n");
    write_src("cyc_b.suru", "use cyc_a\nvary b as 2\n");
    CHECK(check_error(write_src("m_cycle.suru", "use cyc_a\n"),
        "circular module import"), "import cycle rejected");
}

static void test_initialization_order(void) {
    /* Imported module top-level runs before the importer's code. */
    write_src("order_mod.suru",
        "share vary stamp as 0\n"
        "share weave mark taking v as Int\n    set stamp to v\nfinish weave\n"
        "invoke mark using 1\n");
    char out[4096] = {0};
    int rc = build_run("m_init_order",
        write_src("m_order.suru",
            "use order_mod\n"
            "invoke order_mod.mark using 2\n"
            "show order_mod.stamp\n"),
        out, sizeof(out));
    CHECK(rc == 0, "module init order builds+runs");
    CHECK(strcmp(out, "2\n") == 0, "importer statement runs after import init");
}

static void test_single_file_compat(void) {
    char out[4096] = {0};
    int rc = build_run("m_single",
        write_src("m_plain.suru",
            "vary n as 3\nweave triple taking v as Int gives Int\n"
            "    give v times 3\nfinish weave\n"
            "show invoke triple using n\n"),
        out, sizeof(out));
    CHECK(rc == 0, "single-file program still builds+runs");
    CHECK(strcmp(out, "9\n") == 0, "single-file output unchanged");
}

static void test_use_after_function(void) {
    write_src("fnfirst_mod.suru",
        "share weave one gives Int\n    give 1\nfinish weave\n");
    char out[4096] = {0};
    int rc = build_run("m_fn_first",
        write_src("m_fn_first.suru",
            "weave local_fn gives Int\n    give 7\nfinish weave\n"
            "use fnfirst_mod\n"
            "show invoke fnfirst_mod.one\n"),
        out, sizeof(out));
    CHECK(rc == 0, "use after a function declaration builds+runs");
    CHECK(strcmp(out, "1\n") == 0, "use after function output");
}

static void test_subdirectory_resolution(void) {
    mkdir("/tmp/kilo/suru_modules/sub", 0755);
    FILE *f = fopen("/tmp/kilo/suru_modules/sub/deep.suru", "w");
    if (!f) { perror("src"); exit(1); }
    fputs("share weave answer gives Int\n    give 42\nfinish weave\n", f);
    fclose(f);
    f = fopen("/tmp/kilo/suru_modules/sub/submain.suru", "w");
    if (!f) { perror("src"); exit(1); }
    fputs("use deep\nshow invoke deep.answer\n", f);
    fclose(f);
    char exe[1024], cmd[2048], out[4096] = {0};
    snprintf(exe, sizeof(exe), "%s/sub_main.exe", tmpdir);
    snprintf(cmd, sizeof(cmd), "%s build '%s/sub/submain.suru' -o '%s' 2>/dev/null",
             suru_bin, tmpdir, exe);
    int rc = capture(cmd, NULL, 0) == 0;
    if (rc) {
        snprintf(cmd, sizeof(cmd), "'%s' 2>&1", exe);
        capture(cmd, out, sizeof(out));
    }
    CHECK(rc, "module resolves from importing file's directory");
    CHECK(strcmp(out, "42\n") == 0, "subdirectory module output");
    CHECK(check_error(write_src("m_sub_slash.suru", "use sub/deep\n"),
            "expected newline after 'use'"),
        "slash in module name rejected");
}

static void test_import_once(void) {
    /* Diamond: main -> left, right; both -> shared_leaf. */
    write_src("leaf_mod.suru",
        "share vary count as 0\n"
        "share weave inc\n    set count to count plus 1\nfinish weave\n"
        "invoke inc\n");
    write_src("left_mod.suru", "use leaf_mod\ninvoke leaf_mod.inc\n");
    write_src("right_mod.suru", "use leaf_mod\ninvoke leaf_mod.inc\n");
    char out[4096] = {0};
    int rc = build_run("m_diamond",
        write_src("m_diamond.suru",
            "use left_mod\nuse right_mod\nuse leaf_mod\nshow leaf_mod.count\n"),
        out, sizeof(out));
    CHECK(rc == 0, "diamond import builds+runs");
    CHECK(strcmp(out, "3\n") == 0, "module top-level runs once");
}

static void test_local_shadows_module(void) {
    write_src("shadow_mod.suru",
        "share weave value gives Int\n    give 1\nfinish weave\n");
    char out[4096] = {0};
    int rc = build_run("m_shadow",
        write_src("m_shadow.suru",
            "use shadow_mod\n"
            "vary x as 5\n"
            "repeat each x in list{9}\n"
            "    show x\n"
            "finish repeat\n"),
        out, sizeof(out));
    CHECK(rc == 0, "local shadowing builds+runs");
    CHECK(strcmp(out, "9\n") == 0, "loop variable shadows outer binding");
}

int main(void) {
    make_env();
    test_shared_functions();
    test_shared_globals();
    test_private_by_default();
    test_import_errors();
    test_import_cycle();
    test_initialization_order();
    test_single_file_compat();
    test_use_after_function();
    test_subdirectory_resolution();
    test_import_once();
    test_local_shadows_module();
    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
