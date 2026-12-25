/*
 * test_runtime_safety.c - SURU 0.14 runtime stress/lifecycle tests.
 *
 * Covers large values, nested/shared collections, COW detachment, repeated
 * execution, allocation failure and invalid access, and (with
 * SURU_RUNTIME_DEBUG) diagnostic-build dead-object detection.
 */
#include "suru_runtime.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

static int checks = 0;
static int failures = 0;

#define CHECK(cond, msg) do { \
    checks++; \
    if (!(cond)) { \
        failures++; \
        fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, (msg)); \
    } \
} while (0)

static void expect_live(long long want, const char *msg) {
    CHECK(suru_runtime_live_allocations() == want, msg);
}

static int text_is(const SuruText *t, const char *want) {
    SuruText *w = suru_text_from_cstr(want);
    int eq = suru_equal_ref(SURU_KIND_TEXT, (SuruObject *)t,
                            (SuruObject *)w) != 0;
    suru_release((SuruObject *)w);
    return eq;
}

typedef void (*ChildFn)(void);
static void expect_child_fails(ChildFn fn, const char *msg) {
    fflush(stdout);
    fflush(stderr);
    pid_t pid = fork();
    if (pid < 0) { perror("fork"); exit(1); }
    if (pid == 0) {
        fn();
        _exit(0);
    }
    int status = 0;
    waitpid(pid, &status, 0);
    checks++;
    if (!WIFEXITED(status) || WEXITSTATUS(status) == 0) {
        failures++;
        fprintf(stderr, "FAIL %s: child did not fail as expected\n", msg);
    }
}

static void child_alloc_fail_list(void) {
    long long vals[1] = {1};
    suru_test_alloc_fail_after(0);
    (void)suru_list_int(1, vals);
}

static void child_alloc_fail_map(void) {
    SuruText *k = suru_text_from_cstr("k");
    SuruMap *m = suru_map_empty(SURU_KIND_TEXT, SURU_KIND_INT);
    suru_test_alloc_fail_after(0);
    suru_map_insert(m, 0, (const char *)k, 0, NULL, NULL, 0);
}

static void child_alloc_fail_gather(void) {
    SuruList *l = suru_list_ref_kind(SURU_KIND_TEXT, 0, NULL);
    suru_test_alloc_fail_after(0);
    (void)suru_text_gather(l);
}

static void child_list_oob(void) {
    long long vals[1] = {1};
    SuruList *l = suru_list_int(1, vals);
    (void)suru_list_at_int(l, 5, "safety.c", 1);
}

static void child_set_oob(void) {
    SuruSet *s = suru_set_empty(SURU_KIND_INT);
    (void)suru_set_at_int(s, 0, "safety.c", 1);
}

static void child_map_missing(void) {
    SuruMap *m = suru_map_empty(SURU_KIND_TEXT, SURU_KIND_INT);
    SuruText *k = suru_text_from_cstr("missing");
    long long out_i = 0;
    void *out_s = NULL;
    suru_map_get(m, 0, (const char *)k, &out_i, &out_s, "safety.c", 1);
}

static void child_gather_non_list(void) {
    SuruText *t = suru_text_from_cstr("x");
    (void)suru_text_gather((const SuruList *)t);
}

#ifdef SURU_RUNTIME_DEBUG
static void child_debug_retain_freed(void) {
    SuruText *t = suru_text_from_cstr("x");
    suru_release((SuruObject *)t);
    suru_retain((SuruObject *)t);
}

static void child_debug_release_freed(void) {
    SuruText *t = suru_text_from_cstr("x");
    suru_release((SuruObject *)t);
    suru_release((SuruObject *)t);
}
#endif

static void test_large_text(void) {
    size_t n = 100000;
    char *buf = (char *)malloc(n + 1);
    if (!buf) exit(1);
    memset(buf, 'x', n);
    buf[n] = '\0';
    SuruText *t = suru_text_from_cstr(buf);
    CHECK(suru_text_length(t) == (long long)n, "large text code-point length");
    CHECK(suru_text_byte_length(t) == (long long)n, "large text byte length");
    SuruText *last = suru_text_at(t, (long long)n - 1, "safety.c", 1);
    CHECK(text_is(last, "x"), "large text last code point");
    suru_release((SuruObject *)last);
    CHECK(suru_char_code(t, "safety.c", 1) == 'x',
          "large text first char code");
    suru_release((SuruObject *)t);
    free(buf);
    expect_live(0, "large text reclaimed");
}

static void test_large_collections(void) {
    SuruList *l = suru_list_int(0, NULL);
    for (long long i = 0; i < 5000; i++)
        suru_list_append_int(l, i);
    CHECK(suru_list_length(l) == 5000, "large list length");
    long long sum = 0;
    for (long long i = 0; i < 5000; i++)
        sum += suru_list_at_int(l, i, "safety.c", 1);
    CHECK(sum == 12497500, "large list values");
    suru_release((SuruObject *)l);

    SuruSet *s = suru_set_empty(SURU_KIND_INT);
    for (long long i = 0; i < 1000; i++) suru_set_add_int(s, i % 100);
    CHECK(suru_set_length(s) == 100, "large set deduplicates");
    SuruList *sorted = suru_set_sorted(s);
    CHECK(suru_list_length(sorted) == 100 &&
          suru_list_at_int(sorted, 0, "safety.c", 1) == 0 &&
          suru_list_at_int(sorted, 99, "safety.c", 1) == 99,
          "large set sorted view");
    suru_release((SuruObject *)sorted);
    suru_release((SuruObject *)s);

    SuruMap *m = suru_map_empty(SURU_KIND_INT, SURU_KIND_INT);
    for (long long i = 0; i < 1000; i++)
        suru_map_insert(m, 0, NULL, (long long)i * 7, NULL, NULL, 0);
    CHECK(suru_map_length(m) == 1000, "large map length");
    suru_release((SuruObject *)m);
    expect_live(0, "large collections reclaimed");
}

static void test_cow_and_nested(void) {
    SuruList *a = suru_list_int(0, NULL);
    suru_list_append_int(a, 1);
    suru_retain((SuruObject *)a);
    SuruList *b = a; /* alias */
    SuruObject *slot = (SuruObject *)a;
    suru_prepare_mutation(&slot);
    SuruList *detached = (SuruList *)slot;
    CHECK(detached != a, "COW detaches shared list");
    suru_list_append_int(detached, 2);
    CHECK(suru_list_length(b) == 1 && suru_list_length(detached) == 2,
          "COW preserves alias value");
    suru_release((SuruObject *)detached);
    suru_release((SuruObject *)b);

    SuruList *inner1 = suru_list_int(1, (long long[]){1});
    SuruList *inner2 = suru_list_int(1, (long long[]){1});
    SuruObject *arr1[1] = {(SuruObject *)inner1};
    SuruObject *arr2[1] = {(SuruObject *)inner2};
    SuruList *outer1 = suru_list_ref_kind(SURU_KIND_LIST, 1, arr1);
    SuruList *outer2 = suru_list_ref_kind(SURU_KIND_LIST, 1, arr2);
    CHECK(suru_equal_ref(SURU_KIND_LIST, (SuruObject *)outer1,
                         (SuruObject *)outer2) != 0,
          "nested list equality");
    suru_release((SuruObject *)outer1);
    suru_release((SuruObject *)outer2);
    suru_release((SuruObject *)inner1);
    suru_release((SuruObject *)inner2);
    expect_live(0, "COW and nested values reclaimed");
}

static void test_repeated_execution(void) {
    for (int i = 0; i < 200; i++) {
        SuruText *t = suru_text_of_int(i);
        SuruText *j = suru_text_join(t, t);
        suru_release((SuruObject *)t);
        suru_release((SuruObject *)j);
        SuruSet *s = suru_set_empty(SURU_KIND_INT);
        suru_set_add_int(s, i);
        suru_set_add_int(s, i + 1);
        SuruList *sorted = suru_set_sorted(s);
        suru_release((SuruObject *)sorted);
        suru_release((SuruObject *)s);
    }
    expect_live(0, "repeated execution reclaimed");
}

static void test_reinit_shutdown(void) {
    suru_runtime_shutdown();
    suru_runtime_init();
    SuruText *t = suru_text_from_cstr("again");
    CHECK(suru_text_length(t) == 5, "runtime re-init works");
    suru_release((SuruObject *)t);
    expect_live(0, "post-reinit execution reclaimed");
}

int main(void) {
    suru_runtime_init();
    test_large_text();
    test_large_collections();
    test_cow_and_nested();
    test_repeated_execution();
    expect_child_fails(child_alloc_fail_list, "list allocation failure");
    expect_child_fails(child_alloc_fail_map, "map allocation failure");
    expect_child_fails(child_alloc_fail_gather, "gather allocation failure");
    expect_child_fails(child_list_oob, "list out of bounds");
    expect_child_fails(child_set_oob, "set out of bounds");
    expect_child_fails(child_map_missing, "map missing key");
    expect_child_fails(child_gather_non_list, "gather non-list");
#ifdef SURU_RUNTIME_DEBUG
    expect_child_fails(child_debug_retain_freed, "debug retain after free");
    expect_child_fails(child_debug_release_freed, "debug release after free");
#endif
    test_reinit_shutdown();
    expect_live(0, "no live allocations before final shutdown");
    suru_runtime_shutdown();
    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
