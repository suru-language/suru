/*
 * test_runtime_memory.c - SURU 0.4 runtime memory tests.
 *
 * Exercises reference counting, copy-on-write detachment, map storage,
 * deterministic reclamation, allocation-failure reporting, and shutdown.
 * Built with ASan/UBSan where available; every allocation must be
 * accounted for and freed.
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
    checks++;
    if (got != want) {
        failures++;
        fprintf(stderr, "FAIL %s:%d: %s (live %lld, want %lld)\n",
                __FILE__, __LINE__, msg, got, want);
    }
}

static void test_list_lifecycle(void) {
    long long vals[3] = { 1, 2, 3 };
    for (int i = 0; i < 1000; i++) {
        SuruList *l = suru_list_int(3, vals);
        if (!l) { CHECK(0, "list allocation"); return; }
        suru_release(l);
    }
    expect_live(0, "1000 list constructions reclaimed");

    SuruList *l = suru_list_int(3, vals);
    CHECK(suru_list_length(l) == 3, "list length");
    CHECK(suru_list_at_int(l, 1, NULL, 0) == 2, "list access");
    suru_release(l);
    expect_live(0, "single list reclaimed");
}

static void test_copy_on_write(void) {
    long long vals[2] = { 1, 2 };
    SuruList *a = suru_list_int(2, vals);
    suru_retain(a);            /* alias holds a second reference */
    SuruList *slot = a;

    SuruList *b = suru_prepare_mutation(&slot);
    CHECK(b != a, "shared storage detaches");
    CHECK(slot == b, "slot points at unique storage");
    suru_list_append_int(b, 3);
    CHECK(suru_list_length(a) == 2, "alias keeps original length");
    CHECK(suru_list_at_int(a, 0, NULL, 0) == 1, "alias keeps original values");
    CHECK(suru_list_length(b) == 3, "detached copy mutated");

    suru_release(a);           /* drop alias */
    suru_release(b);           /* drop slot ownership */
    expect_live(0, "COW clone reclaimed");

    /* Unique storage mutates in place with no clone. */
    SuruList *c = suru_list_int(1, vals);
    SuruList *cslot = c;
    SuruList *d = suru_prepare_mutation(&cslot);
    CHECK(d == c, "unique storage not cloned");
    suru_release(c);
    expect_live(0, "unique storage reclaimed");
}

static void test_shared_iteration_snapshot(void) {
    long long vals[3] = { 10, 20, 30 };
    SuruList *live = suru_list_int(3, vals);
    SuruList *snapshot = live;
    suru_retain(snapshot);          /* loop snapshot */

    SuruList *slot = live;
    SuruList *uniq = suru_prepare_mutation(&slot);
    CHECK(uniq != live, "mutation during iteration detaches");
    suru_list_append_int(uniq, 40);

    CHECK(suru_list_length(snapshot) == 3, "snapshot length unchanged");
    CHECK(suru_list_at_int(snapshot, 2, NULL, 0) == 30, "snapshot value unchanged");

    /* `live` aliased the slot's reference, which prepare_mutation moved to
     * the clone; it is borrowed here and must not be released separately. */
    suru_release(uniq);
    suru_release(snapshot);
    expect_live(0, "snapshot and mutated copy reclaimed");
}

static void test_maps(void) {
    for (int i = 0; i < 500; i++) {
        SuruMap *m = suru_map_empty(SURU_KIND_TEXT, SURU_KIND_INT);
        SuruText *alpha = suru_text_from_cstr("alpha");
        SuruText *beta = suru_text_from_cstr("beta");
        suru_map_insert(m, 0, (const char *)alpha, 1, NULL, NULL, 0);
        suru_map_insert(m, 0, (const char *)beta, 2, NULL, NULL, 0);
        long long out_i = 0;
        suru_map_get(m, 0, (const char *)beta, &out_i, NULL, NULL, 0);
        if (out_i != 2) { CHECK(0, "map get"); }
        CHECK(suru_map_contains(m, 0, (const char *)alpha) != 0, "content key lookup");
        suru_map_remove(m, 0, (const char *)alpha, NULL, 0);
        suru_release((SuruObject *)alpha);
        suru_release((SuruObject *)beta);
        suru_release(m);
    }
    expect_live(0, "500 map lifecycles reclaimed");

    SuruMap *m = suru_map_empty(SURU_KIND_TEXT, SURU_KIND_TEXT);
    SuruText *k = suru_text_from_cstr("k");
    SuruText *v1 = suru_text_from_cstr("v1");
    suru_map_insert(m, 0, (const char *)k, 0, (const char *)v1, NULL, 0);
    CHECK(suru_map_contains(m, 0, (const char *)k) != 0, "text key content lookup");
    {
        SuruText *nope = suru_text_from_cstr("nope");
        CHECK(suru_map_contains(m, 0, (const char *)nope) == 0, "absent text key");
        suru_release((SuruObject *)nope);
    }
    void *out_s = NULL;
    suru_map_get(m, 0, (const char *)k, NULL, &out_s, NULL, 0);
    CHECK(out_s && suru_equal_ref(SURU_KIND_TEXT, out_s, v1), "text value retrieval");
    suru_release((SuruObject *)out_s);

    SuruText *v2 = suru_text_from_cstr("v2");
    suru_map_replace(m, 0, (const char *)k, 0, (const char *)v2, NULL, 0);
    out_s = NULL;
    suru_map_get(m, 0, (const char *)k, NULL, &out_s, NULL, 0);
    CHECK(out_s && suru_equal_ref(SURU_KIND_TEXT, out_s, v2), "text value replacement");
    suru_release((SuruObject *)out_s);
    suru_release((SuruObject *)v1);
    suru_release((SuruObject *)v2);

    /* COW clone of a map is independent. */
    SuruMap *slot = m;
    suru_retain(m);
    SuruMap *copy = suru_prepare_mutation(&slot);
    CHECK(copy != m, "shared map detaches");
    SuruText *extra = suru_text_from_cstr("extra");
    suru_map_insert(copy, 0, (const char *)extra, 0, (const char *)extra, NULL, 0);
    CHECK(suru_map_contains(m, 0, (const char *)extra) == 0, "original map unchanged");
    CHECK(suru_map_contains(copy, 0, (const char *)extra) != 0, "copy has new key");

    suru_release(m);
    suru_release(copy);
    suru_release((SuruObject *)extra);
    suru_release((SuruObject *)k);
    expect_live(0, "map COW reclaimed");
}

static void test_sets_and_nesting(void) {
    /* Sets: duplicates collapse, discard never errors, released fully. */
    SuruSet *s = suru_set_empty(SURU_KIND_INT);
    suru_set_add_int(s, 3);
    suru_set_add_int(s, 1);
    suru_set_add_int(s, 3);
    CHECK(suru_set_length(s) == 2, "set collapses duplicates");
    CHECK(suru_set_contains_int(s, 3) != 0, "set membership");
    suru_set_discard_int(s, 3);
    suru_set_discard_int(s, 42);
    CHECK(suru_set_length(s) == 1, "set discard");
    suru_release(s);
    expect_live(0, "set reclaimed");

    /* Nested: a list owns its children; releasing it frees the tree. */
    long long inner_vals[2] = { 1, 2 };
    SuruList *inner1 = suru_list_int(2, inner_vals);
    SuruList *inner2 = suru_list_int(1, inner_vals);
    SuruObject *children[2] = { (SuruObject *)inner1, (SuruObject *)inner2 };
    SuruList *outer = suru_list_ref_kind(SURU_KIND_LIST, 2, children);
    suru_release((SuruObject *)inner1);
    suru_release((SuruObject *)inner2);
    CHECK(suru_list_length(outer) == 2, "nested outer length");
    SuruObject *got = suru_list_at_ref(outer, 0, NULL, 0);
    CHECK(suru_list_length(got) == 2, "nested inner length");
    suru_release(got);
    suru_release(outer);
    expect_live(0, "nested tree reclaimed");

    /* Nested structural equality. */
    SuruList *a1 = suru_list_int(2, inner_vals);
    SuruObject *c1[1] = { (SuruObject *)a1 };
    SuruList *a = suru_list_ref_kind(SURU_KIND_LIST, 1, c1);
    suru_release((SuruObject *)a1);
    SuruList *b1 = suru_list_int(2, inner_vals);
    SuruObject *c2[1] = { (SuruObject *)b1 };
    SuruList *b = suru_list_ref_kind(SURU_KIND_LIST, 1, c2);
    suru_release((SuruObject *)b1);
    CHECK(suru_equal_ref(SURU_KIND_LIST, (SuruObject *)a, (SuruObject *)b),
          "nested structural equality");
    suru_release(a);
    suru_release(b);
    expect_live(0, "nested equality operands reclaimed");
}

static void test_text_objects(void) {
    SuruText *a = suru_text_from_cstr("caf\xc3\xa9");
    SuruText *b = suru_text_from_cstr("!");
    SuruText *j = suru_text_join(a, b);
    SuruText *want_j = suru_text_from_cstr("caf\xc3\xa9!");
    CHECK(suru_equal_ref(SURU_KIND_TEXT, (SuruObject *)j, (SuruObject *)want_j),
          "text join equality");
    CHECK(suru_text_length(a) == 4, "text code-point length");
    SuruText *n = suru_text_of_int(-12);
    SuruText *want_n = suru_text_from_cstr("-12");
    CHECK(suru_equal_ref(SURU_KIND_TEXT, (SuruObject *)n, (SuruObject *)want_n),
          "text_of int");
    SuruText *t = suru_text_of_bool(1);
    SuruText *want_t = suru_text_from_cstr("true");
    CHECK(suru_equal_ref(SURU_KIND_TEXT, (SuruObject *)t, (SuruObject *)want_t),
          "text_of bool");
    suru_release(want_j);
    suru_release(want_n);
    suru_release(want_t);
    suru_release(a);
    suru_release(b);
    suru_release(j);
    suru_release(n);
    suru_release(t);
    expect_live(0, "text objects reclaimed");
}

static void test_set_algebra(void) {
    SuruSet *a = suru_set_empty(SURU_KIND_INT);
    suru_set_add_int(a, 1); suru_set_add_int(a, 2); suru_set_add_int(a, 3);
    SuruSet *b = suru_set_empty(SURU_KIND_INT);
    suru_set_add_int(b, 3); suru_set_add_int(b, 4);
    SuruSet *u = suru_set_union(a, b);
    SuruSet *i = suru_set_intersection(a, b);
    SuruSet *d = suru_set_difference(a, b);
    CHECK(suru_set_length(a) == 3 && suru_set_length(b) == 2,
          "set algebra leaves operands unchanged");
    CHECK(suru_set_length(u) == 4, "union length");
    CHECK(suru_set_length(i) == 1 && suru_set_contains_int(i, 3), "intersection");
    CHECK(suru_set_length(d) == 2 && !suru_set_contains_int(d, 3), "difference");
    suru_release(u); suru_release(i); suru_release(d);
    suru_release(a); suru_release(b);
    expect_live(0, "set algebra reclaimed");
}

static void test_text_access(void) {
    SuruText *t = suru_text_from_cstr("caf\xc3\xa9");
    SuruText *at = suru_text_at(t, 3, NULL, 0);
    SuruText *want = suru_text_from_cstr("\xc3\xa9");
    CHECK(suru_equal_ref(SURU_KIND_TEXT, (SuruObject *)at, (SuruObject *)want),
          "text at returns one code point");
    SuruList *parts = suru_list_ref_kind(SURU_KIND_TEXT, 2,
        (SuruObject *[]){ (SuruObject *)t, (SuruObject *)want });
    SuruText *g = suru_text_gather(parts);
    SuruText *want_g = suru_text_from_cstr("caf\xc3\xa9\xc3\xa9");
    CHECK(suru_equal_ref(SURU_KIND_TEXT, (SuruObject *)g, (SuruObject *)want_g),
          "text gather concatenates");
    suru_release(g); suru_release(want_g);
    suru_release(parts);
    suru_release(at); suru_release(want); suru_release(t);
    expect_live(0, "text access reclaimed");
}

static void test_sorted_views(void) {
    SuruSet *s = suru_set_empty(SURU_KIND_INT);
    suru_set_add_int(s, 3); suru_set_add_int(s, 1); suru_set_add_int(s, 2);
    SuruList *l = suru_set_sorted(s);
    CHECK(suru_list_length(l) == 3, "sorted set length");
    CHECK(suru_list_at_int(l, 0, NULL, 0) == 1 &&
          suru_list_at_int(l, 2, NULL, 0) == 3, "sorted set ascending order");
    suru_release(l);
    suru_release(s);
    SuruMap *m = suru_map_empty(SURU_KIND_TEXT, SURU_KIND_INT);
    SuruText *kb = suru_text_from_cstr("b");
    SuruText *ka = suru_text_from_cstr("a");
    suru_map_insert(m, 0, (const char *)kb, 2, NULL, NULL, 0);
    suru_map_insert(m, 0, (const char *)ka, 1, NULL, NULL, 0);
    suru_release((SuruObject *)kb);
    suru_release((SuruObject *)ka);
    SuruList *keys = suru_map_sorted_keys(m);
    SuruText *first = suru_list_at_text(keys, 0, NULL, 0);
    SuruText *want = suru_text_from_cstr("a");
    CHECK(suru_equal_ref(SURU_KIND_TEXT, (SuruObject *)first, (SuruObject *)want),
          "sorted map keys ascending");
    suru_release(first); suru_release(want);
    suru_release(keys);
    suru_release(m);
    expect_live(0, "sorted views reclaimed");
}

static void test_bool_and_empty(void) {
    SuruList *empty = suru_list_bool(0, NULL);
    CHECK(suru_list_length(empty) == 0, "empty list length");
    suru_release(empty);
    SuruMap *em = suru_map_empty(SURU_KIND_INT, SURU_KIND_BOOL);
    CHECK(suru_map_length(em) == 0, "empty map length");
    suru_release(em);
    expect_live(0, "empty collections reclaimed");
}

static void test_allocation_failure(void) {
    fflush(stdout);
    pid_t pid = fork();
    if (pid == 0) {
        /* Child: first allocation fails; runtime must exit nonzero. */
        suru_test_alloc_fail_after(0);
        (void)suru_list_int(3, (const long long[]){1, 2, 3});
        _exit(0); /* not reached */
    }
    int status = 0;
    waitpid(pid, &status, 0);
    CHECK(WIFEXITED(status) && WEXITSTATUS(status) != 0,
          "allocation failure exits nonzero");
    suru_test_alloc_fail_after(-1); /* reset */
}

int main(void) {
    suru_runtime_init();
    test_list_lifecycle();
    test_copy_on_write();
    test_shared_iteration_snapshot();
    test_maps();
    test_sets_and_nesting();
    test_text_objects();
    test_set_algebra();
    test_text_access();
    test_sorted_views();
    test_bool_and_empty();
    test_allocation_failure();
    expect_live(0, "no live allocations before shutdown");
    suru_runtime_shutdown();
    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}