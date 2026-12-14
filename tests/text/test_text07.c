/*
 * test_text07.c - SURU 0.7 Text traversal and length regressions.
 *
 * Runs SURU programs through the native compiler at -O0 and -O1 and checks
 * sequential `repeat each` over Text (Unicode, empty, trailing multi-byte,
 * skip/leave) plus O(1) cached length behavior.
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
    snprintf(tmpdir, sizeof(tmpdir), "/tmp/kilo/suru_text07");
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

static void expect_output(const char *name, const char *content,
                          const char *expected) {
    char o0[4096] = {0}, o1[4096] = {0};
    int r0 = build_run_level("o0", name, content, 0, o0, sizeof(o0));
    int r1 = build_run_level("o1", name, content, 1, o1, sizeof(o1));
    CHECK(r0 == 0, name);
    CHECK(r1 == 0, name);
    if (r0 == 0) CHECK(strcmp(o0, expected) == 0, name);
    if (r1 == 0) CHECK(strcmp(o1, expected) == 0, name);
    CHECK(strcmp(o0, o1) == 0, "O0/O1 identical (text)");
}

static void test_iteration(void) {
    expect_output("t_ascii",
        "repeat each c in text{abc}\n    show c\nfinish repeat\n",
        "a\nb\nc\n");

    expect_output("t_accent",
        "repeat each c in text{café}\n    show c\nfinish repeat\n",
        "c\na\nf\né\n");

    expect_output("t_supplementary",
        "repeat each c in text{a😀b}\n    show c\nfinish repeat\n",
        "a\n😀\nb\n");

    expect_output("t_empty",
        "vary n as 0\nrepeat each c in text{}\n    set n to n plus 1\nfinish repeat\nshow n\n",
        "0\n");

    expect_output("t_trailing_multibyte",
        "repeat each c in text{aé}\n    show c\nfinish repeat\n",
        "a\né\n");

    expect_output("t_skip",
        "repeat each c in text{abcd}\n"
        "    choose\n        when c is text{b}\n            skip repeat\n    finish choose\n"
        "    show c\nfinish repeat\n",
        "a\nc\nd\n");

    expect_output("t_leave",
        "repeat each c in text{abcd}\n"
        "    choose\n        when c is text{c}\n            leave repeat\n    finish choose\n"
        "    show c\nfinish repeat\n",
        "a\nb\n");

    expect_output("t_nested",
        "vary count as 0\n"
        "repeat each a in text{ab}\n"
        "    repeat each b in text{xy}\n"
        "        set count to count plus 1\n"
        "    finish repeat\n"
        "finish repeat\nshow count\n",
        "4\n");

    expect_output("t_mutation_snapshot",
        "vary s as text{ab}\n"
        "repeat each c in s\n"
        "    set s to text{zzz}\n"
        "    show c\n"
        "finish repeat\nshow s\n",
        "a\nb\nzzz\n");

    expect_output("t_length",
        "show invoke length using text{café}\n"
        "show invoke length using text{}\n"
        "show invoke length using text{😀}\n",
        "4\n0\n1\n");
}

static void test_errors(void) {
    char out[4096];
    int r = build_run_level("o0", "t_read_bad_utf8",
        "show invoke read_text using text{/tmp/kilo/suru_text07/bad_utf8.txt}\n",
        0, out, sizeof(out));
    CHECK(r == 1, "read_text rejects invalid UTF-8");
    CHECK(strstr(out, "not valid UTF-8") != NULL, "invalid UTF-8 diagnostic");

    r = build_run_level("o0", "t_read_missing",
        "show invoke read_text using text{/tmp/kilo/suru_text07/missing.txt}\n",
        0, out, sizeof(out));
    CHECK(r == 1, "read_text missing file traps");
    CHECK(strstr(out, "cannot open") != NULL, "missing file diagnostic");
}

int main(void) {
    make_env();
    FILE *f = fopen("/tmp/kilo/suru_text07/bad_utf8.txt", "wb");
    if (f) { fwrite("\xff\xfe", 1, 2, f); fclose(f); }
    test_iteration();
    test_errors();
    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
