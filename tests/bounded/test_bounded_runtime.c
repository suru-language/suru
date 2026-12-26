/* SURU 0.15 bounded runtime unit tests: storage, capacity, alignment,
 * regions, fixed List of Int, allowed failure preservation/recovery. */
#include "bounded_runtime.h"
#include "bounded_text.h"

#include <stdio.h>
#include <string.h>

static int checks = 0;
static int failures = 0;
#define CHECK(cond, msg) do { \
    checks++; \
    if (!(cond)) { failures++; fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, (msg)); } \
} while (0)

static int test_capacity_arithmetic(void) {
    size_t out = 0;
    CHECK(suru_bounded_checked_add(10, 20, &out) == SURU_BND_OK && out == 30,
          "checked add");
    CHECK(suru_bounded_checked_add((size_t)-1, 1, &out) == SURU_BND_ERR_CAPACITY_OVERFLOW,
          "checked add overflow");
    CHECK(suru_bounded_checked_mul(6, 7, &out) == SURU_BND_OK && out == 42,
          "checked mul");
    CHECK(suru_bounded_checked_mul((size_t)-1, 2, &out) == SURU_BND_ERR_CAPACITY_OVERFLOW,
          "checked mul overflow");
    CHECK(suru_bounded_checked_align(1, 8, &out) == SURU_BND_OK && out == 8,
          "checked align");
    CHECK(suru_bounded_checked_align(8, 8, &out) == SURU_BND_OK && out == 8,
          "checked align exact");
    CHECK(suru_bounded_checked_align(1, 3, &out) == SURU_BND_ERR_ALIGNMENT,
          "checked align invalid");
    CHECK(suru_bounded_checked_align((size_t)-1, 16, &out) == SURU_BND_ERR_CAPACITY_OVERFLOW,
          "checked align overflow");
    return failures;
}

static int test_regions(void) {
    _Alignas(16) unsigned char storage[64];
    SuruBoundedRegion r;
    void *out = NULL;
    CHECK(suru_bounded_region_init(&r, storage, sizeof(storage), 8) == SURU_BND_OK,
          "region init");
    CHECK(suru_bounded_region_validate(&r) == SURU_BND_OK, "region validate");
    CHECK(suru_bounded_region_alloc(&r, 3, 16, &out) == SURU_BND_OK && out != NULL,
          "region aligned alloc");
    CHECK(((size_t)((unsigned char *)out - storage) % 16) == 0, "region alignment respected");
    void *out2 = NULL;
    CHECK(suru_bounded_region_alloc(&r, 10, 8, &out2) == SURU_BND_OK && out2 != NULL,
          "region second alloc");
    CHECK(suru_bounded_region_alloc(&r, 1000, 8, &out2) == SURU_BND_ERR_REGION_EXHAUSTED,
          "region exhaustion");
    CHECK(out2 == NULL, "failed alloc clears out on exhaustion");
    CHECK(suru_bounded_region_reset(&r) == SURU_BND_OK, "region reset");
    CHECK(r.used == 0, "region reset clears used");
    CHECK(suru_bounded_region_alloc(&r, 64, 8, &out) == SURU_BND_OK, "region reuse after reset");
    CHECK(suru_bounded_region_alloc(&r, 1, 8, &out2) == SURU_BND_ERR_REGION_EXHAUSTED,
          "region exactly full rejects extra");
    CHECK(suru_bounded_region_destroy(&r) == SURU_BND_OK, "region destroy");
    CHECK(suru_bounded_region_alloc(&r, 1, 1, &out) == SURU_BND_ERR_REGION_LIFETIME,
          "alloc after destroy rejects");
    CHECK(suru_bounded_region_reset(&r) == SURU_BND_ERR_REGION_LIFETIME,
          "reset after destroy rejects");
    CHECK(suru_bounded_region_destroy(&r) == SURU_BND_ERR_REGION_LIFETIME,
          "double destroy rejects");
    CHECK(suru_bounded_region_init(&r, NULL, 10, 8) == SURU_BND_ERR_REGION_INVALID_ACCESS,
          "null base rejected");
    CHECK(suru_bounded_region_init(&r, storage, 10, 3) == SURU_BND_ERR_ALIGNMENT,
          "bad align rejected");
    unsigned char *unaligned = storage + 1;
    CHECK(suru_bounded_region_init(&r, unaligned, 10, 8) == SURU_BND_ERR_ALIGNMENT,
          "unaligned base rejected");
    return failures;
}

static int test_list_fixed(void) {
    long long storage[8 + 2];
    long long vals[3] = {10, 20, 30};
    long long out = 0, out2 = 0;
    CHECK(suru_bounded_list_int_try_init(storage, 8, vals, 3) == SURU_BND_OK,
          "list init");
    CHECK(suru_bounded_list_int_try_len(storage, &out) == SURU_BND_OK && out == 3,
          "list len");
    CHECK(suru_bounded_list_int_try_at(storage, 1, &out) == SURU_BND_OK && out == 20,
          "list at");
    CHECK(suru_bounded_list_int_try_at(storage, -1, &out) == SURU_BND_ERR_BOUNDS,
          "list negative index");
    CHECK(suru_bounded_list_int_try_at(storage, 3, &out) == SURU_BND_ERR_BOUNDS,
          "list index == len");
    CHECK(suru_bounded_list_int_try_replace(storage, 2, 99) == SURU_BND_OK,
          "list replace");
    CHECK(suru_bounded_list_int_try_at(storage, 2, &out) == SURU_BND_OK && out == 99,
          "list replace value");
    CHECK(suru_bounded_list_int_try_replace(storage, 7, 99) == SURU_BND_ERR_BOUNDS,
          "list replace bounds");
    CHECK(suru_bounded_list_int_try_append(storage, 40) == SURU_BND_OK,
          "list append within cap");
    CHECK(suru_bounded_list_int_try_len(storage, &out) == SURU_BND_OK && out == 4,
          "list len after append");
    for (int i = 4; i < 8; i++)
        CHECK(suru_bounded_list_int_try_append(storage, 50 + i) == SURU_BND_OK,
              "list fill to capacity");
    CHECK(suru_bounded_list_int_try_len(storage, &out) == SURU_BND_OK && out == 8,
          "list at capacity");
    CHECK(suru_bounded_list_int_try_append(storage, 77) == SURU_BND_ERR_CAPACITY_EXHAUSTED,
          "append capacity plus one");
    CHECK(suru_bounded_list_int_try_len(storage, &out) == SURU_BND_OK && out == 8,
          "failed append preserves length");
    CHECK(suru_bounded_list_int_try_at(storage, 0, &out2) == SURU_BND_OK && out2 == 10,
          "failed append preserves first element");
    CHECK(suru_bounded_list_int_try_at(storage, 7, &out2) == SURU_BND_OK && out2 == 57,
          "failed append preserves last element");
    CHECK(suru_bounded_list_int_try_remove(storage, 0) == SURU_BND_OK,
          "list remove");
    CHECK(suru_bounded_list_int_try_len(storage, &out) == SURU_BND_OK && out == 7,
          "list len after remove");
    CHECK(suru_bounded_list_int_try_at(storage, 0, &out2) == SURU_BND_OK && out2 == 20,
          "list remove shift");
    CHECK(suru_bounded_list_int_try_remove(storage, 7) == SURU_BND_ERR_BOUNDS,
          "list remove bounds");
    CHECK(suru_bounded_list_int_try_append(storage, 88) == SURU_BND_OK,
          "append after remove succeeds");
    CHECK(suru_bounded_list_int_try_at(storage, 7, &out2) == SURU_BND_OK && out2 == 88,
          "append after remove value");

    /* Empty capacity and capacity + 1 edge cases. */
    long long empty_storage[2];
    CHECK(suru_bounded_list_int_try_init(empty_storage, 0, NULL, 0) == SURU_BND_OK,
          "zero-cap list init");
    CHECK(suru_bounded_list_int_try_len(empty_storage, &out) == SURU_BND_OK && out == 0,
          "zero-cap list len");
    CHECK(suru_bounded_list_int_try_at(empty_storage, 0, &out) == SURU_BND_ERR_BOUNDS,
          "zero-cap list at");
    CHECK(suru_bounded_list_int_try_append(empty_storage, 1) == SURU_BND_ERR_CAPACITY_EXHAUSTED,
          "zero-cap list append rejected");
    CHECK(suru_bounded_list_int_try_init(empty_storage, 1, vals, 2) == SURU_BND_ERR_CAPACITY_EXHAUSTED,
          "init count > cap rejected");
    CHECK(suru_bounded_list_int_try_init(empty_storage, -1, NULL, 0) == SURU_BND_ERR_INVALID_CAPACITY,
          "negative cap rejected");
    CHECK(suru_bounded_list_int_try_init(NULL, 1, NULL, 0) == SURU_BND_ERR_INVALID_ACCESS,
          "null list rejected");
    /* Corrupt/invalid capacity header guarded. */
    long long corrupt[2] = {0, 1048577};
    CHECK(suru_bounded_list_int_try_len(corrupt, &out) == SURU_BND_ERR_INVALID_CAPACITY,
          "oversized cap rejected");
    long long corrupt2[2] = {5, 3};
    CHECK(suru_bounded_list_int_try_len(corrupt2, &out) == SURU_BND_ERR_INVALID_ACCESS,
          "len > cap rejected");
    return failures;
}

static int test_list_bool(void) {
    long long storage[8 + 2];
    long long vals[3] = {1, 0, 1};
    long long out = 0;
    CHECK(suru_bounded_list_bool_try_init(storage, 8, vals, 3) == SURU_BND_OK,
          "bool list init");
    CHECK(suru_bounded_list_bool_try_len(storage, &out) == SURU_BND_OK && out == 3,
          "bool list len");
    CHECK(suru_bounded_list_bool_try_at(storage, 0, &out) == SURU_BND_OK && out == 1,
          "bool list at true");
    CHECK(suru_bounded_list_bool_try_at(storage, 1, &out) == SURU_BND_OK && out == 0,
          "bool list at false");
    CHECK(suru_bounded_list_bool_try_at(storage, -1, &out) == SURU_BND_ERR_BOUNDS,
          "bool list negative index");
    CHECK(suru_bounded_list_bool_try_at(storage, 3, &out) == SURU_BND_ERR_BOUNDS,
          "bool list index len");
    CHECK(suru_bounded_list_bool_try_append(storage, 0) == SURU_BND_OK,
          "bool append false");
    CHECK(suru_bounded_list_bool_try_append(storage, 2) == SURU_BND_ERR_INVALID_ELEMENT,
          "bool append rejects non-canonical element");
    CHECK(suru_bounded_list_bool_try_len(storage, &out) == SURU_BND_OK && out == 4,
          "failed bool append preserves length");
    CHECK(suru_bounded_list_bool_try_at(storage, 3, &out) == SURU_BND_OK && out == 0,
          "failed bool append preserves stored element");
    CHECK(suru_bounded_list_bool_try_replace(storage, 1, 1) == SURU_BND_OK,
          "bool replace");
    CHECK(suru_bounded_list_bool_try_at(storage, 1, &out) == SURU_BND_OK && out == 1,
          "bool replace value");
    CHECK(suru_bounded_list_bool_try_replace(storage, 0, 7) == SURU_BND_ERR_INVALID_ELEMENT,
          "bool replace invalid element");
    CHECK(suru_bounded_list_bool_try_replace(storage, 7, 1) == SURU_BND_ERR_BOUNDS,
          "bool replace bounds");
    CHECK(suru_bounded_list_bool_try_remove(storage, 0) == SURU_BND_OK,
          "bool remove");
    CHECK(suru_bounded_list_bool_try_at(storage, 0, &out) == SURU_BND_OK && out == 1,
          "bool remove shift");
    CHECK(suru_bounded_list_bool_try_len(storage, &out) == SURU_BND_OK && out == 3,
          "bool len after remove");
    while (suru_bounded_list_bool_try_len(storage, &out) == SURU_BND_OK && out < 8)
        CHECK(suru_bounded_list_bool_try_append(storage, 1) == SURU_BND_OK,
              "bool fill capacity");
    CHECK(suru_bounded_list_bool_try_append(storage, 0) == SURU_BND_ERR_CAPACITY_EXHAUSTED,
          "bool capacity exhaustion");
    CHECK(suru_bounded_list_bool_try_len(storage, &out) == SURU_BND_OK && out == 8,
          "bool failed append preserves capacity length");
    long long badvals[1] = {9};
    CHECK(suru_bounded_list_bool_try_init(storage, 8, badvals, 1) == SURU_BND_ERR_INVALID_ELEMENT,
          "bool init rejects invalid element");
    long long empty_storage[2];
    CHECK(suru_bounded_list_bool_try_init(empty_storage, 0, NULL, 0) == SURU_BND_OK,
          "empty bool list init");
    CHECK(suru_bounded_list_bool_try_append(empty_storage, 1) == SURU_BND_ERR_CAPACITY_EXHAUSTED,
          "empty bool list capacity");
    return failures;
}

int main(void) {
    test_capacity_arithmetic();
    test_regions();
    test_list_fixed();
    test_list_bool();
    printf("bounded runtime: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
