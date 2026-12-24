/*
 * test_runtime_values.c - SURU 0.13 runtime differential value tests.
 *
 * Covers the migrated entry points (Text constructors, join, Text at, typed
 * set algebra and sorted Int/Bool set views) plus ownership, nesting fallback,
 * structural equality, and failure paths. The same test compiles against both
 * the C-only reference archive and the mixed SURU runtime archive; outputs
 * must match byte-for-byte.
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

static void test_text_at_values(void) {
    SuruText *t = suru_text_from_cstr("caf\xc3\xa9!\xf0\x9f\x98\x80");
    static const char *want[] = {
        "c", "a", "f", "\xc3\xa9", "!", "\xf0\x9f\x98\x80"
    };
    for (int i = 0; i < 6; i++) {
        SuruText *ch = suru_text_at(t, i, NULL, 0);
        CHECK(text_eq_cstr(ch, want[i]), "text_at code-point index");
        suru_release((SuruObject *)ch);
    }
    SuruText *comb = suru_text_from_cstr("e\xcc\x81");
    SuruText *c0 = suru_text_at(comb, 0, NULL, 0);
    SuruText *c1 = suru_text_at(comb, 1, NULL, 0);
    CHECK(text_eq_cstr(c0, "e") && text_eq_cstr(c1, "\xcc\x81"),
          "text_at combining marks are separate code points");
    SuruText *invalid_tail = suru_text_from_cstr("a\xff");
    SuruText *a0 = suru_text_at(invalid_tail, 0, NULL, 0);
    CHECK(text_eq_cstr(a0, "a"),
          "text_at succeeds at target before invalid trailing UTF-8");
    suru_retain((SuruObject *)t);
    SuruText *shared = suru_text_at(t, 3, NULL, 0);
    CHECK(text_eq_cstr(shared, "\xc3\xa9"), "text_at shared operand");
    suru_release((SuruObject *)shared);
    suru_release((SuruObject *)t);
    suru_release((SuruObject *)a0);
    suru_release((SuruObject *)c0);
    suru_release((SuruObject *)c1);
    suru_release((SuruObject *)comb);
    suru_release((SuruObject *)invalid_tail);
    suru_release((SuruObject *)t);
    expect_live(0, "text_at values reclaimed");
}

static void test_set_sorted_int_values(void) {
    SuruSet *s = suru_set_empty(SURU_KIND_INT);
    suru_set_add_int(s, 3);
    suru_set_add_int(s, 1);
    suru_set_add_int(s, 2);
    suru_set_add_int(s, 1);
    SuruList *l = suru_set_sorted(s);
    CHECK(suru_list_length(l) == 3 &&
          suru_list_at_int(l, 0, NULL, 0) == 1 &&
          suru_list_at_int(l, 1, NULL, 0) == 2 &&
          suru_list_at_int(l, 2, NULL, 0) == 3,
          "sorted Int ascending");
    CHECK(suru_set_length(s) == 3 &&
          suru_set_at_int(s, 0, NULL, 0) == 3 &&
          suru_set_at_int(s, 1, NULL, 0) == 1 &&
          suru_set_at_int(s, 2, NULL, 0) == 2,
          "sorted leaves Int set unchanged");
    suru_list_append_int(l, 4);
    CHECK(suru_list_length(l) == 4 &&
          suru_list_at_int(l, 3, NULL, 0) == 4,
          "sorted Int list has Int element kind");
    suru_retain(s);
    SuruList *shared = suru_set_sorted(s);
    CHECK(suru_list_length(shared) == 3,
          "sorted shared Int set succeeds");
    suru_release(shared);
    suru_release(s);
    suru_release(l);
    suru_release(s);
    expect_live(0, "sorted Int set reclaimed");

    SuruSet *empty = suru_set_empty(SURU_KIND_INT);
    SuruList *el = suru_set_sorted(empty);
    CHECK(suru_list_length(el) == 0, "empty sorted Int");
    suru_list_append_int(el, 9);
    CHECK(suru_list_length(el) == 1 &&
          suru_list_at_int(el, 0, NULL, 0) == 9,
          "empty sorted Int list has Int kind");
    suru_release(el);
    suru_release(empty);

    SuruSet *one = suru_set_empty(SURU_KIND_INT);
    suru_set_add_int(one, 42);
    SuruList *ol = suru_set_sorted(one);
    CHECK(suru_list_length(ol) == 1 &&
          suru_list_at_int(ol, 0, NULL, 0) == 42,
          "singleton sorted Int");
    suru_release(ol);
    suru_release(one);

    SuruSet *ext = suru_set_empty(SURU_KIND_INT);
    suru_set_add_int(ext, 9223372036854775807LL);
    suru_set_add_int(ext, (-9223372036854775807LL - 1));
    suru_set_add_int(ext, 0);
    SuruList *xl = suru_set_sorted(ext);
    CHECK(suru_list_length(xl) == 3 &&
          suru_list_at_int(xl, 0, NULL, 0) == (-9223372036854775807LL - 1) &&
          suru_list_at_int(xl, 1, NULL, 0) == 0 &&
          suru_list_at_int(xl, 2, NULL, 0) == 9223372036854775807LL,
          "sorted Int extremes");
    suru_release(xl);
    suru_release(ext);
    expect_live(0, "sorted Int edge cases reclaimed");
}

static void test_set_sorted_bool_values(void) {
    SuruSet *s = suru_set_empty(SURU_KIND_BOOL);
    suru_set_add_bool(s, 1);
    suru_set_add_bool(s, 0);
    SuruList *l = suru_set_sorted(s);
    CHECK(suru_list_length(l) == 2 &&
          suru_list_at_bool(l, 0, NULL, 0) == 0 &&
          suru_list_at_bool(l, 1, NULL, 0) == 1,
          "sorted Bool false before true");
    CHECK(suru_set_length(s) == 2 &&
          suru_set_at_bool(s, 0, NULL, 0) == 1 &&
          suru_set_at_bool(s, 1, NULL, 0) == 0,
          "sorted leaves Bool set unchanged");
    suru_list_append_bool(l, 1);
    CHECK(suru_list_length(l) == 3 &&
          suru_list_at_bool(l, 2, NULL, 0) == 1,
          "sorted Bool list has Bool element kind");
    suru_release(l);
    suru_release(s);

    SuruSet *empty = suru_set_empty(SURU_KIND_BOOL);
    SuruList *el = suru_set_sorted(empty);
    CHECK(suru_list_length(el) == 0, "empty sorted Bool");
    suru_list_append_bool(el, 0);
    CHECK(suru_list_length(el) == 1 &&
          suru_list_at_bool(el, 0, NULL, 0) == 0,
          "empty sorted Bool list has Bool kind");
    suru_release(el);
    suru_release(empty);

    SuruSet *one = suru_set_empty(SURU_KIND_BOOL);
    suru_set_add_bool(one, 1);
    SuruList *ol = suru_set_sorted(one);
    CHECK(suru_list_length(ol) == 1 &&
          suru_list_at_bool(ol, 0, NULL, 0) == 1,
          "singleton sorted Bool");
    suru_release(ol);
    suru_release(one);
    expect_live(0, "sorted Bool set reclaimed");
}

static void test_set_sorted_fallbacks(void) {
    SuruSet *ts = suru_set_empty(SURU_KIND_TEXT);
    SuruText *beta = suru_text_from_cstr("beta");
    SuruText *alpha = suru_text_from_cstr("alpha");
    SuruText *cafe = suru_text_from_cstr("caf\xc3\xa9");
    suru_set_add_text(ts, beta);
    suru_set_add_text(ts, alpha);
    suru_set_add_text(ts, cafe);
    SuruList *tl = suru_set_sorted(ts);
    SuruText *x0 = suru_list_at_text(tl, 0, NULL, 0);
    SuruText *x1 = suru_list_at_text(tl, 1, NULL, 0);
    SuruText *x2 = suru_list_at_text(tl, 2, NULL, 0);
    CHECK(suru_list_length(tl) == 3 &&
          text_eq_cstr(x0, "alpha") &&
          text_eq_cstr(x1, "beta") &&
          text_eq_cstr(x2, "caf\xc3\xa9"),
          "sorted Text fallback ascending bytes");
    suru_release((SuruObject *)x0);
    suru_release((SuruObject *)x1);
    suru_release((SuruObject *)x2);
    suru_release(tl);
    suru_release((SuruObject *)beta);
    suru_release((SuruObject *)alpha);
    suru_release((SuruObject *)cafe);
    suru_release(ts);

    long long onev[1] = {1};
    SuruList *inner = suru_list_int(1, onev);
    SuruSet *ns = suru_set_empty(SURU_KIND_LIST);
    suru_set_add_ref(ns, (SuruObject *)inner);
    suru_release((SuruObject *)inner);
    SuruList *nl = suru_set_sorted(ns);
    CHECK(suru_list_length(nl) == 1,
          "singleton non-orderable set falls back to C");
    SuruObject *got = suru_list_at_ref(nl, 0, NULL, 0);
    CHECK(suru_equal_ref(SURU_KIND_LIST, got, (SuruObject *)inner) != 0,
          "nested fallback element preserved");
    suru_release(got);
    suru_release(nl);
    suru_release(ns);

    SuruSet *empty_nested = suru_set_empty(SURU_KIND_LIST);
    SuruList *enl = suru_set_sorted(empty_nested);
    CHECK(suru_list_length(enl) == 0,
          "empty non-orderable set falls back to C");
    suru_release(enl);
    suru_release(empty_nested);
    expect_live(0, "sorted fallbacks reclaimed");
}

static SuruList *make_int_list2(long long a, long long b) {
    long long vals[2] = {a, b};
    return suru_list_int(2, vals);
}

static SuruSet *make_int_set2(long long a, long long b) {
    SuruSet *s = suru_set_empty(SURU_KIND_INT);
    suru_set_add_int(s, a);
    suru_set_add_int(s, b);
    return s;
}

static void test_structural_equality(void) {
    CHECK(suru_equal_int(42, 42) != 0 && suru_equal_int(42, 43) == 0,
          "int equality");
    CHECK(suru_equal_bool(2, 1) != 0 && suru_equal_bool(0, 0) != 0 &&
          suru_equal_bool(0, -1) == 0 && suru_equal_bool(2, 0) == 0,
          "bool equality normalizes truth values");

    SuruText *t1 = suru_text_from_cstr("caf\xc3\xa9");
    SuruText *t2 = suru_text_from_cstr("caf\xc3\xa9");
    SuruText *t3 = suru_text_from_cstr("cafe");
    SuruText *bad1 = suru_text_from_cstr("\xff");
    SuruText *bad2 = suru_text_from_cstr("\xff");
    SuruText *bad3 = suru_text_from_cstr("\xfe");
    CHECK(suru_equal_ref(SURU_KIND_TEXT, (SuruObject *)t1,
                         (SuruObject *)t2) != 0, "text byte equality");
    CHECK(suru_equal_ref(SURU_KIND_TEXT, (SuruObject *)t1,
                         (SuruObject *)t3) == 0, "text byte inequality");
    CHECK(suru_equal_ref(SURU_KIND_INT, (SuruObject *)t1,
                         (SuruObject *)t2) != 0,
          "equal_ref ignores the kind argument");
    CHECK(suru_equal_ref(SURU_KIND_TEXT, (SuruObject *)bad1,
                         (SuruObject *)bad2) != 0 &&
          suru_equal_ref(SURU_KIND_TEXT, (SuruObject *)bad1,
                         (SuruObject *)bad3) == 0,
          "text comparison is raw bytes, not UTF-8 validation");
    CHECK(suru_equal_ref(SURU_KIND_TEXT, NULL, NULL) != 0,
          "both null objects equal through identity fast path");
    CHECK(suru_equal_ref(SURU_KIND_TEXT, (SuruObject *)t1, NULL) == 0 &&
          suru_equal_ref(SURU_KIND_TEXT, NULL, (SuruObject *)t1) == 0,
          "one null object is unequal");
    CHECK(suru_equal_ref(SURU_KIND_TEXT, (SuruObject *)t1,
                         (SuruObject *)t1) != 0, "object identity fast path");

    SuruList *l1 = make_int_list2(1, 2);
    SuruList *l2 = make_int_list2(1, 2);
    SuruList *l3 = make_int_list2(2, 1);
    CHECK(suru_equal_ref(SURU_KIND_LIST, (SuruObject *)l1,
                         (SuruObject *)l2) != 0, "list ordered equality");
    CHECK(suru_equal_ref(SURU_KIND_LIST, (SuruObject *)l1,
                         (SuruObject *)l3) == 0,
          "list order matters");
    CHECK(suru_equal_ref(SURU_KIND_LIST, (SuruObject *)l1,
                         (SuruObject *)l1) != 0, "list identity fast path");

    SuruSet *si1 = make_int_set2(1, 2);
    SuruSet *si2 = make_int_set2(2, 1);
    SuruSet *si3 = make_int_set2(1, 3);
    CHECK(suru_equal_ref(SURU_KIND_SET, (SuruObject *)si1,
                         (SuruObject *)si2) != 0,
          "set unordered equality");
    CHECK(suru_equal_ref(SURU_KIND_SET, (SuruObject *)si1,
                         (SuruObject *)si3) == 0, "set membership matters");
    CHECK(suru_equal_ref(SURU_KIND_SET, (SuruObject *)l1,
                         (SuruObject *)si1) == 0, "kind mismatch unequal");

    SuruSet *sl1 = suru_set_empty(SURU_KIND_LIST);
    SuruSet *sl2 = suru_set_empty(SURU_KIND_LIST);
    SuruSet *sl3 = suru_set_empty(SURU_KIND_LIST);
    suru_set_add_ref(sl1, (SuruObject *)l1);
    suru_set_add_ref(sl2, (SuruObject *)l2);
    suru_set_add_ref(sl3, (SuruObject *)l3);
    CHECK(suru_equal_ref(SURU_KIND_SET, (SuruObject *)sl1,
                         (SuruObject *)sl2) != 0,
          "nested set-of-list structural equality");
    CHECK(suru_equal_ref(SURU_KIND_SET, (SuruObject *)sl1,
                         (SuruObject *)sl3) == 0,
          "nested set-of-list inequality");

    SuruText *ka = suru_text_from_cstr("a");
    SuruText *kb = suru_text_from_cstr("b");
    SuruText *va = suru_text_from_cstr("x");
    SuruText *vb = suru_text_from_cstr("y");
    SuruText *ka2 = suru_text_from_cstr("a");
    SuruText *kb2 = suru_text_from_cstr("b");
    SuruText *va2 = suru_text_from_cstr("x");
    SuruText *vb2 = suru_text_from_cstr("y");
    SuruText *vz = suru_text_from_cstr("z");
    SuruMap *m1 = suru_map_empty(SURU_KIND_TEXT, SURU_KIND_TEXT);
    SuruMap *m2 = suru_map_empty(SURU_KIND_TEXT, SURU_KIND_TEXT);
    SuruMap *m3 = suru_map_empty(SURU_KIND_TEXT, SURU_KIND_TEXT);
    SuruMap *m4 = suru_map_empty(SURU_KIND_TEXT, SURU_KIND_TEXT);
    suru_map_insert(m1, 0, (const char *)ka, 0, (const char *)va, NULL, 0);
    suru_map_insert(m1, 0, (const char *)kb, 0, (const char *)vb, NULL, 0);
    suru_map_insert(m2, 0, (const char *)kb2, 0, (const char *)vb2, NULL, 0);
    suru_map_insert(m2, 0, (const char *)ka2, 0, (const char *)va2, NULL, 0);
    suru_map_insert(m3, 0, (const char *)kb, 0, (const char *)vb, NULL, 0);
    suru_map_insert(m3, 0, (const char *)ka, 0, (const char *)vz, NULL, 0);
    suru_map_insert(m4, 0, (const char *)ka, 0, (const char *)va, NULL, 0);
    CHECK(suru_equal_ref(SURU_KIND_MAP, (SuruObject *)m1,
                         (SuruObject *)m2) != 0,
          "map unordered key/value equality");
    CHECK(suru_equal_ref(SURU_KIND_MAP, (SuruObject *)m1,
                         (SuruObject *)m3) == 0, "map value matters");
    CHECK(suru_equal_ref(SURU_KIND_MAP, (SuruObject *)m1,
                         (SuruObject *)m4) == 0, "map length/key matters");

    SuruMap *ms1 = suru_map_empty(SURU_KIND_TEXT, SURU_KIND_SET);
    SuruMap *ms2 = suru_map_empty(SURU_KIND_TEXT, SURU_KIND_SET);
    SuruMap *ms3 = suru_map_empty(SURU_KIND_TEXT, SURU_KIND_SET);
    suru_map_insert(ms1, 0, (const char *)ka, 0, (const char *)si1, NULL, 0);
    suru_map_insert(ms2, 0, (const char *)ka2, 0, (const char *)si2, NULL, 0);
    suru_map_insert(ms3, 0, (const char *)ka, 0, (const char *)si3, NULL, 0);
    CHECK(suru_equal_ref(SURU_KIND_MAP, (SuruObject *)ms1,
                         (SuruObject *)ms2) != 0,
          "nested map-of-set structural equality");
    CHECK(suru_equal_ref(SURU_KIND_MAP, (SuruObject *)ms1,
                         (SuruObject *)ms3) == 0,
          "nested map-of-set inequality");

    SuruObject *maps1[1] = {(SuruObject *)m1};
    SuruObject *maps2[1] = {(SuruObject *)m2};
    SuruList *lm1 = suru_list_ref_kind(SURU_KIND_MAP, 1, maps1);
    SuruList *lm2 = suru_list_ref_kind(SURU_KIND_MAP, 1, maps2);
    CHECK(suru_equal_ref(SURU_KIND_LIST, (SuruObject *)lm1,
                         (SuruObject *)lm2) != 0,
          "nested list-of-map structural equality");

    SuruObject *pair_a[2] = {(SuruObject *)l1, (SuruObject *)l1};
    SuruObject *pair_b[2] = {(SuruObject *)l1, (SuruObject *)l2};
    SuruList *lp1 = suru_list_ref_kind(SURU_KIND_LIST, 2, pair_a);
    SuruList *lp2 = suru_list_ref_kind(SURU_KIND_LIST, 2, pair_b);
    CHECK(suru_equal_ref(SURU_KIND_LIST, (SuruObject *)lp1,
                         (SuruObject *)lp2) != 0,
          "shared and aliased children compare structurally");

    suru_release(lp1);
    suru_release(lp2);
    suru_release(lm1);
    suru_release(lm2);
    suru_release(ms1);
    suru_release(ms2);
    suru_release(ms3);
    suru_release(m1);
    suru_release(m2);
    suru_release(m3);
    suru_release(m4);
    suru_release((SuruObject *)ka);
    suru_release((SuruObject *)kb);
    suru_release((SuruObject *)va);
    suru_release((SuruObject *)vb);
    suru_release((SuruObject *)ka2);
    suru_release((SuruObject *)kb2);
    suru_release((SuruObject *)va2);
    suru_release((SuruObject *)vb2);
    suru_release((SuruObject *)vz);
    suru_release(sl1);
    suru_release(sl2);
    suru_release(sl3);
    suru_release(si1);
    suru_release(si2);
    suru_release(si3);
    suru_release(l1);
    suru_release(l2);
    suru_release(l3);
    suru_release((SuruObject *)t1);
    suru_release((SuruObject *)t2);
    suru_release((SuruObject *)t3);
    suru_release((SuruObject *)bad1);
    suru_release((SuruObject *)bad2);
    suru_release((SuruObject *)bad3);
    expect_live(0, "structural equality operands reclaimed");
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

static void child_text_at_null(void) {
    (void)suru_text_at(NULL, 0, "values.c", 1);
}

static void child_text_at_negative(void) {
    SuruText *t = suru_text_from_cstr("abc");
    (void)suru_text_at(t, -1, "values.c", 1);
}

static void child_text_at_out_of_range(void) {
    SuruText *t = suru_text_from_cstr("abc");
    (void)suru_text_at(t, 3, "values.c", 1);
}

static void child_text_at_empty(void) {
    SuruText *t = suru_text_from_cstr("");
    (void)suru_text_at(t, 0, "values.c", 1);
}

static void child_text_at_invalid(void) {
    SuruText *t = suru_text_from_cstr("a\xff");
    (void)suru_text_at(t, 1, "values.c", 1);
}

static void child_text_at_overlong(void) {
    SuruText *t = suru_text_from_cstr("\xc0\x80");
    (void)suru_text_at(t, 0, "values.c", 1);
}

static void child_set_sorted_null(void) {
    (void)suru_set_sorted(NULL);
}

static void child_set_sorted_non_set(void) {
    SuruText *t = suru_text_from_cstr("x");
    (void)suru_set_sorted((const SuruSet *)t);
}

static void child_set_sorted_nested_many(void) {
    long long a[1] = {1};
    long long b[1] = {2};
    SuruList *l1 = suru_list_int(1, a);
    SuruList *l2 = suru_list_int(1, b);
    SuruSet *s = suru_set_empty(SURU_KIND_LIST);
    suru_set_add_ref(s, (SuruObject *)l1);
    suru_set_add_ref(s, (SuruObject *)l2);
    (void)suru_set_sorted(s);
}

static void child_alloc_fail_text_at(void) {
    SuruText *t = suru_text_from_cstr("abc");
    suru_test_alloc_fail_after(0);
    (void)suru_text_at(t, 1, "values.c", 1);
}

static void child_alloc_fail_text_at_second(void) {
    SuruText *t = suru_text_from_cstr("abc");
    suru_test_alloc_fail_after(1);
    (void)suru_text_at(t, 1, "values.c", 1);
}

static void child_alloc_fail_sorted_int(void) {
    SuruSet *s = suru_set_empty(SURU_KIND_INT);
    suru_set_add_int(s, 2);
    suru_set_add_int(s, 1);
    suru_test_alloc_fail_after(0);
    (void)suru_set_sorted(s);
}

static void child_alloc_fail_sorted_int_second(void) {
    SuruSet *s = suru_set_empty(SURU_KIND_INT);
    suru_set_add_int(s, 2);
    suru_set_add_int(s, 1);
    suru_test_alloc_fail_after(1);
    (void)suru_set_sorted(s);
}

static void child_alloc_fail_sorted_bool(void) {
    SuruSet *s = suru_set_empty(SURU_KIND_BOOL);
    suru_set_add_bool(s, 1);
    suru_set_add_bool(s, 0);
    suru_test_alloc_fail_after(0);
    (void)suru_set_sorted(s);
}

static void child_alloc_fail_sorted_bool_second(void) {
    SuruSet *s = suru_set_empty(SURU_KIND_BOOL);
    suru_set_add_bool(s, 1);
    suru_set_add_bool(s, 0);
    suru_test_alloc_fail_after(1);
    (void)suru_set_sorted(s);
}

static void test_failure_paths(void) {
    expect_child_fails(child_mismatched_kinds, "mismatched set kinds");
    expect_child_fails(child_non_set, "set algebra on non-set");
    expect_child_fails(child_null_set, "set algebra on null");
    expect_child_fails(child_alloc_fail_text, "text_of_int allocation failure");
    expect_child_fails(child_alloc_fail_join, "text_join allocation failure");
    expect_child_fails(child_alloc_fail_set, "set_union allocation failure");
    expect_child_fails(child_text_at_null, "text_at on null");
    expect_child_fails(child_text_at_negative, "text_at negative index");
    expect_child_fails(child_text_at_out_of_range, "text_at out of range");
    expect_child_fails(child_text_at_empty, "text_at empty out of range");
    expect_child_fails(child_text_at_invalid, "text_at invalid UTF-8");
    expect_child_fails(child_text_at_overlong, "text_at overlong UTF-8");
    expect_child_fails(child_set_sorted_null, "sorted on null");
    expect_child_fails(child_set_sorted_non_set, "sorted on non-set");
    expect_child_fails(child_set_sorted_nested_many,
                       "sorted nested set fallback error");
    expect_child_fails(child_alloc_fail_text_at,
                       "text_at allocation failure");
    expect_child_fails(child_alloc_fail_text_at_second,
                       "text_at second allocation failure");
    expect_child_fails(child_alloc_fail_sorted_int,
                       "sorted Int allocation failure");
    expect_child_fails(child_alloc_fail_sorted_int_second,
                       "sorted Int second allocation failure");
    expect_child_fails(child_alloc_fail_sorted_bool,
                       "sorted Bool allocation failure");
    expect_child_fails(child_alloc_fail_sorted_bool_second,
                       "sorted Bool second allocation failure");
    suru_test_alloc_fail_after(-1);
}

static unsigned long long rand_next(unsigned long long *state) {
    *state = (*state) * 6364136223846793005ULL + 1442695040888963407ULL;
    return *state;
}

static void test_randomized_differential(void) {
    unsigned long long state = 1469598103934665603ULL;
    for (int iter = 0; iter < 40; iter++) {
        int n = 3 + (int)(rand_next(&state) % 10ULL);
        SuruSet *s = suru_set_empty(SURU_KIND_INT);
        for (int j = 0; j < n; j++) {
            long long v = (long long)(rand_next(&state) % 2001ULL) - 1000;
            suru_set_add_int(s, v);
        }
        SuruList *l = suru_set_sorted(s);
        long long m = suru_set_length(s);
        CHECK(suru_list_length(l) == m, "randomized sorted length");
        long long prev = 0;
        for (long long k = 0; k < m; k++) {
            long long x = suru_list_at_int(l, k, NULL, 0);
            if (k > 0) CHECK(x >= prev, "randomized sorted ascending");
            CHECK(suru_set_contains_int(s, x) != 0,
                  "randomized sorted element present in set");
            prev = x;
        }
        suru_release(l);
        suru_release(s);

        SuruSet *bs = suru_set_empty(SURU_KIND_BOOL);
        int want_n = 0;
        if (rand_next(&state) & 1ULL) { suru_set_add_bool(bs, 1); want_n++; }
        if (rand_next(&state) & 1ULL) { suru_set_add_bool(bs, 0); want_n++; }
        SuruList *bl = suru_set_sorted(bs);
        CHECK(suru_list_length(bl) == want_n,
              "randomized sorted Bool length");
        if (want_n == 2)
            CHECK(suru_list_at_bool(bl, 0, NULL, 0) == 0 &&
                  suru_list_at_bool(bl, 1, NULL, 0) == 1,
                  "randomized sorted Bool order");
        suru_release(bl);
        suru_release(bs);
    }

    SuruText *t = suru_text_from_cstr("a\xc3\xa9\xe2\x82\xac\xf0\x9f\x98\x80z\xcc\x81");
    static const char *want[] = {
        "a", "\xc3\xa9", "\xe2\x82\xac", "\xf0\x9f\x98\x80", "z", "\xcc\x81"
    };
    for (int iter = 0; iter < 40; iter++) {
        long long idx = (long long)(rand_next(&state) % 6ULL);
        SuruText *ch = suru_text_at(t, idx, NULL, 0);
        CHECK(text_eq_cstr(ch, want[idx]), "randomized text_at code point");
        suru_release((SuruObject *)ch);
    }
    suru_release((SuruObject *)t);
    expect_live(0, "randomized differential calls reclaimed");
}

static void test_repeated_calls(void) {
    for (int i = 0; i < 200; i++) {
        SuruText *t = suru_text_of_int(i - 100);
        SuruText *j = suru_text_join(t, t);
        SuruText *tch = suru_text_at(t, 0, NULL, 0);
        suru_release((SuruObject *)tch);
        suru_release((SuruObject *)t);
        suru_release((SuruObject *)j);
        SuruSet *a = suru_set_empty(SURU_KIND_INT);
        SuruSet *b = suru_set_empty(SURU_KIND_INT);
        suru_set_add_int(a, i);
        suru_set_add_int(a, i + 2);
        suru_set_add_int(a, i + 1);
        suru_set_add_int(b, i);
        suru_set_add_int(b, i + 1);
        SuruList *srt = suru_set_sorted(a);
        suru_release(srt);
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
    test_text_at_values();
    test_set_sorted_int_values();
    test_set_sorted_bool_values();
    test_set_sorted_fallbacks();
    test_structural_equality();
    test_failure_paths();
    test_randomized_differential();
    test_repeated_calls();
    expect_live(0, "no live allocations before shutdown");
    suru_runtime_shutdown();
    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
