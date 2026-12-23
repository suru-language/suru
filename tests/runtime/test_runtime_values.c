/*
 * test_runtime_values.c - SURU 0.12 runtime differential value tests.
 *
 * Covers the migrated entry points (Text constructors, join, typed set
 * algebra) plus ownership, nesting fallback, and failure paths. The same
 * test compiles against both the C-only reference archive and the mixed
 * SURU runtime archive; outputs must match byte-for-byte.
 */
#include "suru_runtime.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

static int failures = 0;
static int checks = 0;

#define CHECK(cond, msg) do { \
    checks++; \
    if (!(cond)) { \
        failures++; \
        fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, (msg)); \
    } \
} while (0)

static void expect_live(long long want, const char *msg) {
    long long got = suru_runtime_live_allocations();
    if (got != want) {
        failures++;
        fprintf(stderr, "FAIL %s:%d: %s (live %lld, want %lld)\n",
                __FILE__, __LINE__, msg, got, want);
    }
    checks++;
}

static int text_eq_cstr(const SuruText *t, const char *s) {
    if (!t) return 0;
    SuruText *want = suru_text_from_cstr(s);
    int eq = suru_equal_ref(SURU_KIND_TEXT, (const SuruObject *)t,
                            (const SuruObject *)want) != 0;
    suru_release(want);
    return eq;
}

static void test_text_of_int_values(void) {
    static const long long vals[] = {
        0, 1, -1, 2, 9, 10, -9, -10, 12, -12, 99, 100, -100, 1234567890,
        9223372036854775807LL, (-9223372036854775807LL - 1)
    };
    for (size_t i = 0; i < sizeof(vals) / sizeof(vals[0]); i++) {
        char want[32];
        snprintf(want, sizeof(want), "%lld", vals[i]);
        SuruText *t = suru_text_of_int(vals[i]);
        checks++;
        if (!text_eq_cstr(t, want)) {
            failures++;
            fprintf(stderr, "FAIL: text_of_int(%lld) mismatch\n", vals[i]);
        }
        suru_release((SuruObject *)t);
    }
    expect_live(0, "text_of_int values reclaimed");
}

static void test_text_of_bool_values(void) {
    SuruText *f = suru_text_of_bool(0);
    SuruText *tt = suru_text_of_bool(1);
    SuruText *nz = suru_text_of_bool(42);
    CHECK(text_eq_cstr(f, "false"), "text_of_bool(0)");
    CHECK(text_eq_cstr(tt, "true"), "text_of_bool(1)");
    CHECK(text_eq_cstr(nz, "true"), "text_of_bool(nonzero)");
    suru_release((SuruObject *)f);
    suru_release((SuruObject *)tt);
    suru_release((SuruObject *)nz);
    expect_live(0, "text_of_bool values reclaimed");
}

static void test_text_join_cases(void) {
    SuruText *empty = suru_text_from_cstr("");
    SuruText *cafe = suru_text_from_cstr("caf\xc3\xa9");
    SuruText *bang = suru_text_from_cstr("!");
    SuruText *j1 = suru_text_join(empty, empty);
    SuruText *j2 = suru_text_join(cafe, bang);
    SuruText *j3 = suru_text_join(bang, empty);
    SuruText *j4 = suru_text_join(cafe, cafe);
    SuruText *n1 = suru_text_join(NULL, bang);
    SuruText *n2 = suru_text_join(cafe, NULL);
    SuruText *n3 = suru_text_join(NULL, NULL);
    CHECK(text_eq_cstr(j1, ""), "join empty");
    CHECK(text_eq_cstr(j2, "caf\xc3\xa9!"), "join multibyte");
    CHECK(text_eq_cstr(j3, "!"), "join with empty rhs");
    CHECK(text_eq_cstr(j4, "caf\xc3\xa9" "caf\xc3\xa9"), "join alias");
    CHECK(text_eq_cstr(n1, "!"), "null lhs join");
    CHECK(text_eq_cstr(n2, "caf\xc3\xa9"), "null rhs join");
    CHECK(text_eq_cstr(n3, ""), "null both join");
    suru_release((SuruObject *)j1);
    suru_release((SuruObject *)j2);
    suru_release((SuruObject *)j3);
    suru_release((SuruObject *)j4);
    suru_release((SuruObject *)n1);
    suru_release((SuruObject *)n2);
    suru_release((SuruObject *)n3);
    suru_release((SuruObject *)empty);
    suru_release((SuruObject *)cafe);
    suru_release((SuruObject *)bang);
    expect_live(0, "text_join cases reclaimed");
}

static void test_text_join_ownership(void) {
    SuruText *a = suru_text_from_cstr("ab");
    SuruText *b = suru_text_from_cstr("cd");
    suru_retain((SuruObject *)a);
    suru_retain((SuruObject *)b);
    SuruText *j = suru_text_join(a, b);
    suru_release((SuruObject *)j);
    CHECK(text_eq_cstr(a, "ab") && text_eq_cstr(b, "cd"),
          "join does not mutate operands");
    suru_release((SuruObject *)a);
    suru_release((SuruObject *)b);
    suru_release((SuruObject *)a);
    suru_release((SuruObject *)b);
    expect_live(0, "join operand ownership balanced");
}

static void test_set_algebra_int(void) {
    SuruSet *a = suru_set_empty(SURU_KIND_INT);
    SuruSet *b = suru_set_empty(SURU_KIND_INT);
    suru_set_add_int(a, 3); suru_set_add_int(a, 1); suru_set_add_int(a, 2);
    suru_set_add_int(b, 2); suru_set_add_int(b, 4); suru_set_add_int(b, 5);
    SuruSet *u = suru_set_union(a, b);
    SuruSet *i = suru_set_intersection(a, b);
    SuruSet *d = suru_set_difference(a, b);
    long long want_u[5] = {3, 1, 2, 4, 5};
    int ok = suru_set_length(u) == 5;
    for (int k = 0; k < 5 && ok; k++)
        if (suru_set_at_int(u, k, NULL, 0) != want_u[k]) ok = 0;
    CHECK(ok, "int union order/content");
    for (int k = 0; k < 3 && ok; k++)
        if (suru_set_at_int(a, k, NULL, 0) != want_u[k]) ok = 0;
    CHECK(ok, "int union leaves a unchanged");
    CHECK(suru_set_length(i) == 1 && suru_set_at_int(i, 0, NULL, 0) == 2,
          "int intersection");
    CHECK(suru_set_length(d) == 2 && suru_set_at_int(d, 0, NULL, 0) == 3 &&
          suru_set_at_int(d, 1, NULL, 0) == 1, "int difference");
    CHECK(suru_set_length(b) == 3 && suru_set_at_int(b, 0, NULL, 0) == 2 &&
          suru_set_at_int(b, 2, NULL, 0) == 5, "int union leaves b unchanged");
    suru_release(u); suru_release(i); suru_release(d);
    suru_release(a); suru_release(b);
    expect_live(0, "int set algebra reclaimed");

    SuruSet *e1 = suru_set_empty(SURU_KIND_INT);
    SuruSet *e2 = suru_set_empty(SURU_KIND_INT);
    SuruSet *eu = suru_set_union(e1, e2);
    SuruSet *ei = suru_set_intersection(e1, e2);
    SuruSet *ed = suru_set_difference(e1, e2);
    CHECK(suru_set_length(eu) == 0 && suru_set_length(ei) == 0 &&
          suru_set_length(ed) == 0, "empty int set algebra");
    suru_release(eu); suru_release(ei); suru_release(ed);
    suru_release(e1); suru_release(e2);
    expect_live(0, "empty int set algebra reclaimed");
}

static void test_set_algebra_bool(void) {
    SuruSet *a = suru_set_empty(SURU_KIND_BOOL);
    SuruSet *b = suru_set_empty(SURU_KIND_BOOL);
    suru_set_add_bool(a, 1);
    suru_set_add_bool(a, 0);
    suru_set_add_bool(b, 1);
    SuruSet *u = suru_set_union(a, b);
    SuruSet *i = suru_set_intersection(a, b);
    SuruSet *d = suru_set_difference(a, b);
    CHECK(suru_set_length(u) == 2 && suru_set_contains_bool(u, 1) &&
          suru_set_contains_bool(u, 0), "bool union");
    CHECK(suru_set_length(i) == 1 && suru_set_contains_bool(i, 1),
          "bool intersection");
    CHECK(suru_set_length(d) == 1 && suru_set_contains_bool(d, 0),
          "bool difference");
    suru_release(u); suru_release(i); suru_release(d);
    suru_release(a); suru_release(b);
    expect_live(0, "bool set algebra reclaimed");
}

static void test_set_algebra_text(void) {
    SuruSet *a = suru_set_empty(SURU_KIND_TEXT);
    SuruSet *b = suru_set_empty(SURU_KIND_TEXT);
    SuruText *alpha = suru_text_from_cstr("alpha");
    SuruText *beta = suru_text_from_cstr("beta");
    SuruText *gamma = suru_text_from_cstr("gamma");
    SuruText *alpha2 = suru_text_from_cstr("alpha");
    suru_set_add_text(a, alpha);
    suru_set_add_text(a, beta);
    suru_set_add_text(b, alpha2);
    suru_set_add_text(b, gamma);
    SuruSet *u = suru_set_union(a, b);
    SuruSet *i = suru_set_intersection(a, b);
    SuruSet *d = suru_set_difference(a, b);
    CHECK(suru_set_length(u) == 3 && suru_set_contains_text(u, alpha) &&
          suru_set_contains_text(u, beta) && suru_set_contains_text(u, gamma),
          "text union");
    CHECK(suru_set_length(i) == 1 && suru_set_contains_text(i, alpha2),
          "text intersection");
    CHECK(suru_set_length(d) == 1 && suru_set_contains_text(d, beta),
          "text difference");
    suru_release(u); suru_release(i); suru_release(d);
    suru_release((SuruObject *)alpha);
    suru_release((SuruObject *)beta);
    suru_release((SuruObject *)gamma);
    suru_release((SuruObject *)alpha2);
    suru_release(a); suru_release(b);
    expect_live(0, "text set algebra reclaimed");
}

static void test_set_algebra_ownership(void) {
    SuruSet *a = suru_set_empty(SURU_KIND_INT);
    SuruSet *b = suru_set_empty(SURU_KIND_INT);
    suru_set_add_int(a, 7);
    suru_set_add_int(b, 8);
    suru_retain(a);
    suru_retain(b);
    SuruSet *u = suru_set_union(a, b);
    CHECK(suru_set_length(a) == 1 && suru_set_length(b) == 1 &&
          suru_set_contains_int(a, 7) && suru_set_contains_int(b, 8),
          "shared operands unchanged");
    suru_release(u);
    suru_release(a);
    suru_release(b);
    suru_release(a);
    suru_release(b);
    expect_live(0, "set algebra shared operand ownership balanced");
}

static void test_set_algebra_nested_fallback(void) {
    long long v[1] = {1};
    SuruList *l1 = suru_list_int(1, v);
    SuruList *l2 = suru_list_int(1, v);
    SuruSet *a = suru_set_empty(SURU_KIND_LIST);
    SuruSet *b = suru_set_empty(SURU_KIND_LIST);
    suru_set_add_ref(a, (SuruObject *)l1);
    suru_set_add_ref(b, (SuruObject *)l2);
    suru_release((SuruObject *)l1);
    suru_release((SuruObject *)l2);
    SuruSet *u = suru_set_union(a, b);
    SuruSet *i = suru_set_intersection(a, b);
    CHECK(suru_set_length(u) == 1 && suru_set_length(i) == 1,
          "nested set fallback");
    suru_release(u);
    suru_release(i);
    suru_release(a);
    suru_release(b);
    expect_live(0, "nested set fallback reclaimed");
}

static void expect_child_fails(void (*fn)(void), const char *msg) {
    fflush(stdout);
    fflush(stderr);
    pid_t pid = fork();
    if (pid == 0) {
        fn();
        _exit(0);
    }
    int status = 0;
    waitpid(pid, &status, 0);
    checks++;
    if (!(WIFEXITED(status) && WEXITSTATUS(status) != 0)) {
        failures++;
        fprintf(stderr, "FAIL: %s did not exit nonzero\n", msg);
    }
}

static void child_mismatched_kinds(void) {
    SuruSet *a = suru_set_empty(SURU_KIND_INT);
    SuruSet *b = suru_set_empty(SURU_KIND_BOOL);
    (void)suru_set_union(a, b);
}

static void child_non_set(void) {
    SuruText *t = suru_text_from_cstr("x");
    (void)suru_set_union((const SuruSet *)t, (const SuruSet *)t);
}

static void child_null_set(void) {
    (void)suru_set_union(NULL, NULL);
}

static void child_alloc_fail_text(void) {
    suru_test_alloc_fail_after(0);
    (void)suru_text_of_int(123);
}

static void child_alloc_fail_join(void) {
    SuruText *a = suru_text_from_cstr("a");
    SuruText *b = suru_text_from_cstr("b");
    suru_test_alloc_fail_after(0);
    (void)suru_text_join(a, b);
}

static void child_alloc_fail_set(void) {
    SuruSet *a = suru_set_empty(SURU_KIND_INT);
    SuruSet *b = suru_set_empty(SURU_KIND_INT);
    suru_set_add_int(a, 1);
    suru_set_add_int(b, 2);
    suru_test_alloc_fail_after(0);
    (void)suru_set_union(a, b);
}

static void test_failure_paths(void) {
    expect_child_fails(child_mismatched_kinds, "mismatched set kinds");
    expect_child_fails(child_non_set, "set algebra on non-set");
    expect_child_fails(child_null_set, "set algebra on null");
    expect_child_fails(child_alloc_fail_text, "text_of_int allocation failure");
    expect_child_fails(child_alloc_fail_join, "text_join allocation failure");
    expect_child_fails(child_alloc_fail_set, "set_union allocation failure");
    suru_test_alloc_fail_after(-1);
}

static void test_repeated_calls(void) {
    for (int i = 0; i < 200; i++) {
        SuruText *t = suru_text_of_int(i - 100);
        SuruText *j = suru_text_join(t, t);
        suru_release((SuruObject *)t);
        suru_release((SuruObject *)j);
        SuruSet *a = suru_set_empty(SURU_KIND_INT);
        SuruSet *b = suru_set_empty(SURU_KIND_INT);
        suru_set_add_int(a, i);
        suru_set_add_int(b, i + 1);
        SuruSet *u = suru_set_union(a, b);
        SuruSet *x = suru_set_intersection(a, b);
        SuruSet *d = suru_set_difference(a, b);
        suru_release(u); suru_release(x); suru_release(d);
        suru_release(a); suru_release(b);
    }
    expect_live(0, "repeated migrated calls reclaimed");
}

int main(void) {
    suru_runtime_init();
    test_text_of_int_values();
    test_text_of_bool_values();
    test_text_join_cases();
    test_text_join_ownership();
    test_set_algebra_int();
    test_set_algebra_bool();
    test_set_algebra_text();
    test_set_algebra_ownership();
    test_set_algebra_nested_fallback();
    test_failure_paths();
    test_repeated_calls();
    expect_live(0, "no live allocations before shutdown");
    suru_runtime_shutdown();
    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
