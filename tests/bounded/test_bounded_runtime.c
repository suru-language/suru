/* SURU 0.15 bounded runtime unit tests: storage, capacity, alignment,
 * regions, fixed List of Int, allowed failure preservation/recovery. */
#include "bounded_runtime.h"
#include "bounded_text.h"
#include "bounded_list_text.h"
#include "bounded_coll.h"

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

static int test_bounded_text(void) {
    const unsigned char cake[] = {'c','a','f',0xC3,0xA9,'!',0xF0,0x9F,0x98,0x80};
    SuruBoundedText t = {cake, (long long)sizeof(cake), 6, 0, 1};
    long long out = 0;
    SuruBoundedText v;
    CHECK(suru_bounded_text_try_validate(&t) == SURU_BND_OK, "text validate");
    CHECK(suru_bounded_text_try_len(&t, &out) == SURU_BND_OK && out == 6,
          "text scalar length");
    CHECK(suru_bounded_text_try_byte_len(&t, &out) == SURU_BND_OK &&
          out == 10, "text byte length");
    CHECK(suru_bounded_text_try_at(&t, 3, &v) == SURU_BND_OK &&
          v.byte_len == 2 && v.scalar_len == 1 && v.kind == 3 &&
          memcmp(v.bytes, "\xc3\xa9", 2) == 0, "text at two-byte scalar");
    CHECK(suru_bounded_text_try_at(&t, 5, &v) == SURU_BND_OK &&
          v.byte_len == 4 && memcmp(v.bytes, "\xf0\x9f\x98\x80", 4) == 0,
          "text at four-byte scalar");
    CHECK(suru_bounded_text_try_at(&t, 0, &v) == SURU_BND_OK &&
          v.byte_len == 1 && v.bytes[0] == 'c', "text at first scalar");
    CHECK(suru_bounded_text_try_at(&t, 6, &v) == SURU_BND_ERR_TEXT_INDEX,
          "text at index == scalar len");
    CHECK(suru_bounded_text_try_at(&t, -1, &v) == SURU_BND_ERR_TEXT_INDEX,
          "text at negative index");
    /* Iteration walk over scalar boundaries. */
    long long off = 0;
    int chars = 0;
    long long end = 0;
    while (suru_bounded_text_try_advance(&t, off, &end) == SURU_BND_OK) {
        CHECK(suru_bounded_text_try_char_at_byte(&t, off, &v) == SURU_BND_OK,
              "text char_at_byte iteration");
        CHECK(v.scalar_len == 1 && v.byte_len > 0, "text iteration view size");
        chars++;
        off = end;
        if (off >= t.byte_len) break;
    }
    CHECK(chars == 6 && off == t.byte_len, "text iteration scalar count");
    CHECK(suru_bounded_text_try_advance(&t, 4, &end) == SURU_BND_ERR_INVALID_UTF8,
          "text invalid boundary offset");
    const unsigned char bad[] = {'a', 0xFF};
    SuruBoundedText badt = {bad, 2, 2, 0, 1};
    CHECK(suru_bounded_text_try_at(&badt, 1, &v) == SURU_BND_ERR_INVALID_UTF8,
          "text at invalid UTF-8");
    CHECK(suru_bounded_text_try_at(&badt, 0, &v) == SURU_BND_OK &&
          v.byte_len == 1, "text at before invalid trailing");
    SuruBoundedText empty = {cake, 0, 0, 0, 1};
    CHECK(suru_bounded_text_try_len(&empty, &out) == SURU_BND_OK && out == 0,
          "empty text length");
    CHECK(suru_bounded_text_try_at(&empty, 0, &v) == SURU_BND_ERR_TEXT_INDEX,
          "empty text at out of range");
    SuruBoundedText inval = {NULL, 2, 2, 0, 1};
    CHECK(suru_bounded_text_try_validate(&inval) == SURU_BND_ERR_INVALID_TEXT,
          "invalid text descriptor null bytes");
    /* Equality raw bytes. */
    SuruBoundedText t2 = {cake, (long long)sizeof(cake), 6, 0, 1};
    const unsigned char diffb[] = {'c','a','f','e'};
    SuruBoundedText td = {diffb, 4, 4, 0, 1};
    CHECK(suru_bounded_text_try_equal(&t, &t2, &out) == SURU_BND_OK && out == 1,
          "text equality equal bytes");
    CHECK(suru_bounded_text_try_equal(&t, &td, &out) == SURU_BND_OK && out == 0,
          "text equality different bytes");
    /* Join with inferred/exact capacity and failure preservation. */
    unsigned char jbuf[32];
    SuruBoundedText jr = {0, 0, 0, 0, 0};
    CHECK(suru_bounded_text_try_join(&t, &td, jbuf, 14, &jr) == SURU_BND_OK &&
          jr.byte_len == 14 && jr.scalar_len == 10 && jr.kind == 2 &&
          memcmp(jbuf, cake, sizeof(cake)) == 0 &&
          memcmp(jbuf + sizeof(cake), diffb, 4) == 0, "text join");
    unsigned char small[4] = {'x','y','z','w'};
    SuruBoundedText jr2 = {0, 0, 0, 0, 0};
    CHECK(suru_bounded_text_try_join(&t, &td, small, 4, &jr2) ==
          SURU_BND_ERR_TEXT_BUFFER_EXHAUSTED && jr2.byte_len == 0 &&
          memcmp(small, "xyzw", 4) == 0, "text join capacity failure preserved");
    /* Int/Bool conversions. */
    unsigned char nbuf[20], bbuf[5];
    SuruBoundedText nr = {0, 0, 0, 0, 0};
    CHECK(suru_bounded_text_try_of_int(9223372036854775807LL, nbuf, 20, &nr) ==
          SURU_BND_OK && nr.byte_len == 19 &&
          memcmp(nbuf, "9223372036854775807", 19) == 0, "text_of_int max");
    CHECK(suru_bounded_text_try_of_int((-9223372036854775807LL - 1), nbuf, 20, &nr) ==
          SURU_BND_OK && nr.byte_len == 20 &&
          memcmp(nbuf, "-9223372036854775808", 20) == 0, "text_of_int min");
    CHECK(suru_bounded_text_try_of_int(12, nbuf, 1, &nr) ==
          SURU_BND_ERR_TEXT_BUFFER_EXHAUSTED, "text_of_int capacity failure");
    SuruBoundedText br = {0, 0, 0, 0, 0};
    CHECK(suru_bounded_text_try_of_bool(1, bbuf, 5, &br) == SURU_BND_OK &&
          br.byte_len == 4 && memcmp(bbuf, "true", 4) == 0, "text_of_bool true");
    CHECK(suru_bounded_text_try_of_bool(0, bbuf, 5, &br) == SURU_BND_OK &&
          br.byte_len == 5 && memcmp(bbuf, "false", 5) == 0, "text_of_bool false");
    CHECK(suru_bounded_text_try_of_bool(0, bbuf, 4, &br) ==
          SURU_BND_ERR_TEXT_BUFFER_EXHAUSTED, "text_of_bool capacity failure");
    /* Descriptor copy (bounded function Text return convention). */
    SuruBoundedText cp = {0, 0, 0, 0, 0};
    CHECK(suru_bounded_text_try_copy(&cp, &t) == SURU_BND_OK &&
          cp.bytes == t.bytes && cp.byte_len == t.byte_len &&
          cp.scalar_len == t.scalar_len && cp.capacity == t.capacity &&
          cp.kind == t.kind, "text copy descriptor");
    CHECK(suru_bounded_text_try_copy(&cp, &td) == SURU_BND_OK &&
          cp.kind == 1 && cp.byte_len == 4, "text copy view descriptor");
    SuruBoundedText cps = {0, 0, 0, 0, 0};
    CHECK(suru_bounded_text_try_copy(&cps, &cps) == SURU_BND_ERR_INVALID_TEXT,
          "text copy uninitialized self rejected");
    SuruBoundedText cpbad = {0, 0, 0, 0, 0};
    CHECK(suru_bounded_text_try_copy(&cpbad, &inval) == SURU_BND_ERR_INVALID_TEXT &&
          cpbad.byte_len == 0, "text copy invalid source rejected");
    CHECK(suru_bounded_text_try_copy(NULL, &t) == SURU_BND_ERR_INVALID_ACCESS,
          "text copy null destination rejected");
    return failures;
}

static SuruBoundedText lt_static(const char *s, long long blen, long long slen) {
    SuruBoundedText t;
    t.bytes = (const unsigned char *)s;
    t.byte_len = blen;
    t.scalar_len = slen;
    t.capacity = 0;
    t.kind = 1;
    return t;
}

static int test_bounded_list_text(void) {
    _Alignas(8) unsigned char storage[16 + 40 * 10];
    SuruBoundedText a = lt_static("a", 1, 1);
    SuruBoundedText cafe = lt_static("caf\xc3\xa9", 5, 4);
    SuruBoundedText empty = lt_static("", 0, 0);
    SuruBoundedText emoji = lt_static("\xf0\x9f\x98\x80", 4, 1);
    SuruBoundedText vals[4] = { a, cafe, empty, emoji };
    SuruBoundedText out;
    long long len = -1;

    /* Full validation helper. */
    CHECK(suru_bounded_text_try_validate_full(&a) == SURU_BND_OK,
          "full validate ascii");
    CHECK(suru_bounded_text_try_validate_full(&cafe) == SURU_BND_OK,
          "full validate multibyte");
    SuruBoundedText bad_utf8 = lt_static("\xff", 1, 1);
    CHECK(suru_bounded_text_try_validate_full(&bad_utf8) ==
          SURU_BND_ERR_INVALID_UTF8, "full validate invalid utf8");
    SuruBoundedText bad_scalar = lt_static("a", 1, 2);
    CHECK(suru_bounded_text_try_validate_full(&bad_scalar) ==
          SURU_BND_ERR_INVALID_TEXT, "full validate scalar mismatch");

    /* Init empty then fill, and bounds failures on an empty list. */
    CHECK(suru_bounded_list_text_try_init(storage, 8, NULL, 0) ==
          SURU_BND_OK, "list text init empty");
    CHECK(suru_bounded_list_text_try_len(storage, &len) == SURU_BND_OK &&
          len == 0, "list text empty len");
    CHECK(suru_bounded_list_text_try_at(storage, 0, &out) ==
          SURU_BND_ERR_BOUNDS, "list text at empty bounds");
    CHECK(suru_bounded_list_text_try_remove(storage, 0) ==
          SURU_BND_ERR_BOUNDS, "list text remove empty bounds");
    CHECK(suru_bounded_list_text_try_replace(storage, 0, &a) ==
          SURU_BND_ERR_BOUNDS, "list text replace empty bounds");

    /* Init with mixed Unicode descriptors. */
    CHECK(suru_bounded_list_text_try_init(storage, 8, vals, 4) ==
          SURU_BND_OK, "list text init values");
    CHECK(suru_bounded_list_text_try_len(storage, &len) == SURU_BND_OK &&
          len == 4, "list text init len");
    CHECK(suru_bounded_list_text_try_at(storage, 0, &out) == SURU_BND_OK &&
          out.byte_len == 1 && out.bytes[0] == 'a', "list text at 0");
    CHECK(suru_bounded_list_text_try_at(storage, 1, &out) == SURU_BND_OK &&
          out.byte_len == 5 && out.scalar_len == 4 &&
          memcmp(out.bytes, "caf\xc3\xa9", 5) == 0, "list text at cafe");
    CHECK(suru_bounded_list_text_try_at(storage, 2, &out) == SURU_BND_OK &&
          out.byte_len == 0 && out.scalar_len == 0, "list text at empty");
    CHECK(suru_bounded_list_text_try_at(storage, 3, &out) == SURU_BND_OK &&
          out.byte_len == 4 && out.scalar_len == 1, "list text at emoji");
    CHECK(suru_bounded_list_text_try_at(storage, 4, &out) ==
          SURU_BND_ERR_BOUNDS, "list text at bounds");

    /* Append to exact capacity then exhaustion preserves contents. */
    SuruBoundedText x1 = lt_static("x1", 2, 2);
    SuruBoundedText x2 = lt_static("x2", 2, 2);
    SuruBoundedText x3 = lt_static("x3", 2, 2);
    SuruBoundedText x4 = lt_static("x4", 2, 2);
    CHECK(suru_bounded_list_text_try_append(storage, &x1) == SURU_BND_OK &&
          suru_bounded_list_text_try_append(storage, &x2) == SURU_BND_OK &&
          suru_bounded_list_text_try_append(storage, &x3) == SURU_BND_OK &&
          suru_bounded_list_text_try_append(storage, &x4) == SURU_BND_OK,
          "list text append to capacity");
    CHECK(suru_bounded_list_text_try_len(storage, &len) == SURU_BND_OK &&
          len == 8, "list text len 8");
    CHECK(suru_bounded_list_text_try_append(storage, &x1) ==
          SURU_BND_ERR_CAPACITY_EXHAUSTED, "list text append exhausted");
    CHECK(suru_bounded_list_text_try_len(storage, &len) == SURU_BND_OK &&
          len == 8, "list text exhausted preserves len");
    CHECK(suru_bounded_list_text_try_at(storage, 7, &out) == SURU_BND_OK &&
          out.byte_len == 2 && out.bytes[0] == 'x' && out.bytes[1] == '4',
          "list text exhausted preserves last");

    /* Replace valid + invalid preservation. */
    SuruBoundedText rep = lt_static("repl", 4, 4);
    CHECK(suru_bounded_list_text_try_replace(storage, 1, &rep) == SURU_BND_OK,
          "list text replace");
    CHECK(suru_bounded_list_text_try_at(storage, 1, &out) == SURU_BND_OK &&
          out.byte_len == 4 && memcmp(out.bytes, "repl", 4) == 0,
          "list text replace visible");
    SuruBoundedText bad_utf8_2 = lt_static("\xff", 1, 1);
    CHECK(suru_bounded_list_text_try_replace(storage, 1, &bad_utf8_2) ==
          SURU_BND_ERR_INVALID_UTF8, "list text invalid replace rejected");
    CHECK(suru_bounded_list_text_try_at(storage, 1, &out) == SURU_BND_OK &&
          out.byte_len == 4 && memcmp(out.bytes, "repl", 4) == 0,
          "list text invalid replace preserves");
    CHECK(suru_bounded_list_text_try_append(storage, &bad_scalar) ==
          SURU_BND_ERR_INVALID_TEXT, "list text invalid append rejected");
    CHECK(suru_bounded_list_text_try_len(storage, &len) == SURU_BND_OK &&
          len == 8, "list text invalid append preserves len");

    /* Remove first/middle/last, vacated slot clearing, append after remove. */
    SuruBoundedText keep[8];
    CHECK(suru_bounded_list_text_try_at(storage, 0, &keep[0]) == SURU_BND_OK &&
          suru_bounded_list_text_try_at(storage, 1, &keep[1]) == SURU_BND_OK &&
          suru_bounded_list_text_try_at(storage, 2, &keep[2]) == SURU_BND_OK &&
          suru_bounded_list_text_try_at(storage, 4, &keep[4]) == SURU_BND_OK &&
          suru_bounded_list_text_try_at(storage, 5, &keep[5]) == SURU_BND_OK &&
          suru_bounded_list_text_try_at(storage, 6, &keep[6]) == SURU_BND_OK &&
          suru_bounded_list_text_try_at(storage, 7, &keep[7]) == SURU_BND_OK,
          "list text snapshot before removes");
    CHECK(suru_bounded_list_text_try_remove(storage, 2) == SURU_BND_OK,
          "list text remove middle");
    CHECK(suru_bounded_list_text_try_remove(storage, 0) == SURU_BND_OK,
          "list text remove first");
    CHECK(suru_bounded_list_text_try_remove(storage, 5) == SURU_BND_OK,
          "list text remove last");
    CHECK(suru_bounded_list_text_try_len(storage, &len) == SURU_BND_OK &&
          len == 5, "list text len after removes");
    CHECK(suru_bounded_list_text_try_at(storage, 0, &out) == SURU_BND_OK &&
          out.byte_len == 4 && memcmp(out.bytes, "repl", 4) == 0,
          "list text element 0 after removes");
    CHECK(suru_bounded_list_text_try_at(storage, 1, &out) == SURU_BND_OK &&
          out.byte_len == 4 && out.scalar_len == 1 &&
          out.bytes[0] == 0xf0, "list text element 1 after removes");
    CHECK(suru_bounded_list_text_try_at(storage, 4, &out) == SURU_BND_OK &&
          out.byte_len == 2 && out.bytes[0] == 'x' && out.bytes[1] == '3',
          "list text last after removes");
    {
        int cleared = 1;
        for (int i = 0; i < 40; i++)
            if (storage[16 + 40 * 5 + i] != 0) cleared = 0;
        CHECK(cleared, "list text remove clears vacated slot");
    }
    CHECK(suru_bounded_list_text_try_append(storage, &x4) == SURU_BND_OK,
          "list text append after remove");
    CHECK(suru_bounded_list_text_try_len(storage, &len) == SURU_BND_OK &&
          len == 6, "list text len after append");

    /* Equality: equal/different/empty/different origins. */
    _Alignas(8) unsigned char s2[16 + 40 * 2];
    _Alignas(8) unsigned char s3[16 + 40 * 2];
    long long eq = -1;
    SuruBoundedText two[2] = { a, cafe };
    SuruBoundedText two_copy[2] = { a, cafe };
    SuruBoundedText two_diff[2] = { a, emoji };
    SuruBoundedText one[1] = { a };
    CHECK(suru_bounded_list_text_try_init(s2, 8, two, 2) == SURU_BND_OK &&
          suru_bounded_list_text_try_init(s3, 8, two_copy, 2) == SURU_BND_OK,
          "list text eq init");
    CHECK(suru_bounded_list_text_try_equal(s2, s3, &eq) == SURU_BND_OK &&
          eq == 1, "list text equal");
    CHECK(suru_bounded_list_text_try_equal(s2, s2, &eq) == SURU_BND_OK &&
          eq == 1, "list text self equal");
    CHECK(suru_bounded_list_text_try_init(s3, 8, two_diff, 2) == SURU_BND_OK &&
          suru_bounded_list_text_try_equal(s2, s3, &eq) == SURU_BND_OK &&
          eq == 0, "list text different last equal false");
    CHECK(suru_bounded_list_text_try_init(s3, 8, one, 1) == SURU_BND_OK &&
          suru_bounded_list_text_try_equal(s2, s3, &eq) == SURU_BND_OK &&
          eq == 0, "list text different lengths");
    CHECK(suru_bounded_list_text_try_init(s3, 8, NULL, 0) == SURU_BND_OK &&
          suru_bounded_list_text_try_equal(s3, s3, &eq) == SURU_BND_OK &&
          eq == 1, "list text empty equal");
    /* same bytes different descriptor origins: "café" as a static literal
       and as a view-like slice copy of the same bytes. */
    SuruBoundedText cafe_view = cafe;
    cafe_view.kind = 3;
    cafe_view.capacity = 0;
    SuruBoundedText two2[2] = { a, cafe_view };
    CHECK(suru_bounded_list_text_try_init(s3, 8, two2, 2) == SURU_BND_OK &&
          suru_bounded_list_text_try_equal(s2, s3, &eq) == SURU_BND_OK &&
          eq == 1, "list text equal different origins");

    /* Invalid headers and failed init/append preservation. */
    CHECK(suru_bounded_list_text_try_len(NULL, &len) ==
          SURU_BND_ERR_INVALID_ACCESS, "list text null storage");
    SuruBoundedText bad_vals[2] = { a, bad_utf8 };
    CHECK(suru_bounded_list_text_try_init(storage, 8, bad_vals, 2) ==
          SURU_BND_ERR_INVALID_UTF8, "list text init invalid element rejected");
    CHECK(suru_bounded_list_text_try_len(storage, &len) == SURU_BND_OK &&
          len == 6, "list text failed init preserves header");
    CHECK(suru_bounded_list_text_try_init(storage, 8, vals, 9) ==
          SURU_BND_ERR_INVALID_CAPACITY, "list text init count above cap");
    {
        unsigned char capped[16 + 40 * 2];
        long long bad_cap = 1048577;
        memcpy(capped, &len, 8);
        memcpy(capped + 8, &bad_cap, 8);
        CHECK(suru_bounded_list_text_try_len(capped, &len) ==
              SURU_BND_ERR_INVALID_CAPACITY, "list text invalid cap");
        long long bad_len = 2, cap8 = 8;
        memcpy(capped, &bad_len, 8);
        memcpy(capped + 8, &cap8, 8);
        CHECK(suru_bounded_list_text_try_remove(capped, 1) ==
              SURU_BND_OK, "list text remove on synthesized storage");
    }
    return failures;
}

static int test_bounded_map_set(void) {
    long long len = -1;
    long long out = -1;

    /* Map of Int to Int: cap 8 -> 16 + 8*16 = 144 bytes. */
    _Alignas(8) unsigned char m[16 + 8 * 16];
    _Alignas(8) unsigned char m2[16 + 8 * 16];
    CHECK(suru_bounded_map_try_init(m, 8, 0, 0) == SURU_BND_OK, "map init");
    CHECK(suru_bounded_map_try_len(m, &len) == SURU_BND_OK && len == 0,
          "map empty len");
    CHECK(suru_bounded_map_try_insert(m, 1, 0, 10, 0) == SURU_BND_OK,
          "map insert 1");
    CHECK(suru_bounded_map_try_insert(m, 2, 0, 20, 0) == SURU_BND_OK,
          "map insert 2");
    CHECK(suru_bounded_map_try_insert(m, 1, 0, 99, 0) ==
          SURU_BND_ERR_MAP_DUPLICATE_KEY, "map duplicate key rejected");
    CHECK(suru_bounded_map_try_len(m, &len) == SURU_BND_OK && len == 2,
          "map duplicate key preserves length");
    CHECK(suru_bounded_map_try_contains(m, 2, 0, &out) == SURU_BND_OK &&
          out == 1, "map contains 2");
    CHECK(suru_bounded_map_try_contains(m, 3, 0, &out) == SURU_BND_OK &&
          out == 0, "map contains missing");
    CHECK(suru_bounded_map_try_get(m, 1, 0, &out) == SURU_BND_OK && out == 10,
          "map get 1");
    CHECK(suru_bounded_map_try_get(m, 3, 0, &out) ==
          SURU_BND_ERR_MAP_MISSING_KEY, "map get missing");
    CHECK(suru_bounded_map_try_replace(m, 2, 0, 21, 0) == SURU_BND_OK,
          "map replace 2");
    CHECK(suru_bounded_map_try_replace(m, 9, 0, 9, 0) ==
          SURU_BND_ERR_MAP_MISSING_KEY, "map replace missing");
    CHECK(suru_bounded_map_try_get(m, 2, 0, &out) == SURU_BND_OK && out == 21,
          "map get replaced");
    CHECK(suru_bounded_map_try_key_at(m, 0, &out) == SURU_BND_OK && out == 1,
          "map key_at 0 insertion order");
    CHECK(suru_bounded_map_try_key_at(m, 1, &out) == SURU_BND_OK && out == 2,
          "map key_at 1 insertion order");
    CHECK(suru_bounded_map_try_key_at(m, 2, &out) == SURU_BND_ERR_BOUNDS,
          "map key_at out of bounds");
    CHECK(suru_bounded_map_try_remove(m, 1, 0) == SURU_BND_OK,
          "map remove 1");
    CHECK(suru_bounded_map_try_remove(m, 1, 0) ==
          SURU_BND_ERR_MAP_MISSING_KEY, "map remove missing");
    CHECK(suru_bounded_map_try_len(m, &len) == SURU_BND_OK && len == 1,
          "map len after remove");
    CHECK(suru_bounded_map_try_key_at(m, 0, &out) == SURU_BND_OK && out == 2,
          "map order after remove shift");
    CHECK(suru_bounded_map_try_insert(m, 1, 0, 10, 0) == SURU_BND_OK,
          "map reinsert removed key");
    CHECK(suru_bounded_map_try_key_at(m, 1, &out) == SURU_BND_OK && out == 1,
          "map reinsert order tail");

    /* Map equality is unordered by key and compares values. */
    CHECK(suru_bounded_map_try_init(m2, 8, 0, 0) == SURU_BND_OK &&
          suru_bounded_map_try_insert(m2, 1, 0, 10, 0) == SURU_BND_OK &&
          suru_bounded_map_try_insert(m2, 2, 0, 21, 0) == SURU_BND_OK,
          "map2 init");
    long long eq = -1;
    CHECK(suru_bounded_map_try_equal(m, m2, 0, 0, &eq) == SURU_BND_OK &&
          eq == 1, "map equal unordered");
    CHECK(suru_bounded_map_try_replace(m2, 2, 0, 22, 0) == SURU_BND_OK &&
          suru_bounded_map_try_equal(m, m2, 0, 0, &eq) == SURU_BND_OK &&
          eq == 0, "map equal different value");
    CHECK(suru_bounded_map_try_init(m2, 8, 0, 0) == SURU_BND_OK &&
          suru_bounded_map_try_equal(m, m2, 0, 0, &eq) == SURU_BND_OK &&
          eq == 0, "map equal different length");

    /* Map capacity exhaustion and failure preservation. */
    _Alignas(8) unsigned char smallm[16 + 2 * 16];
    CHECK(suru_bounded_map_try_init(smallm, 2, 0, 0) == SURU_BND_OK &&
          suru_bounded_map_try_insert(smallm, 1, 0, 1, 0) == SURU_BND_OK &&
          suru_bounded_map_try_insert(smallm, 2, 0, 2, 0) == SURU_BND_OK,
          "map fill cap 2");
    CHECK(suru_bounded_map_try_insert(smallm, 3, 0, 3, 0) ==
          SURU_BND_ERR_CAPACITY_EXHAUSTED, "map capacity exhausted");
    CHECK(suru_bounded_map_try_len(smallm, &len) == SURU_BND_OK && len == 2,
          "map capacity failure preserves length");
    CHECK(suru_bounded_map_try_key_at(smallm, 0, &out) == SURU_BND_OK &&
          out == 1, "map capacity failure preserves entries");

    /* Map of Int to Bool validates canonical Bool values. */
    _Alignas(8) unsigned char mb[16 + 8 * 16];
    CHECK(suru_bounded_map_try_init(mb, 8, 0, 1) == SURU_BND_OK,
          "map bool init");
    CHECK(suru_bounded_map_try_insert(mb, 1, 0, 2, 1) ==
          SURU_BND_ERR_INVALID_ELEMENT, "map bool rejects non-canonical");
    CHECK(suru_bounded_map_try_insert(mb, 1, 0, 1, 1) == SURU_BND_OK,
          "map bool insert true");
    CHECK(suru_bounded_map_try_insert(mb, 2, 0, 0, 1) == SURU_BND_OK,
          "map bool insert false");
    CHECK(suru_bounded_map_try_get(mb, 1, 0, &out) == SURU_BND_OK && out == 1,
          "map bool get true");
    CHECK(suru_bounded_map_try_get(mb, 2, 0, &out) == SURU_BND_OK && out == 0,
          "map bool get false");

    /* Sorted map keys: ascending Int keys, source preserved. */
    _Alignas(8) unsigned char ms[16 + 8 * 16];
    _Alignas(8) unsigned char mso[16 + 8 * 8];
    CHECK(suru_bounded_map_try_init(ms, 8, 0, 0) == SURU_BND_OK &&
          suru_bounded_map_try_insert(ms, 3, 0, 30, 0) == SURU_BND_OK &&
          suru_bounded_map_try_insert(ms, 1, 0, 10, 0) == SURU_BND_OK &&
          suru_bounded_map_try_insert(ms, 2, 0, 20, 0) == SURU_BND_OK,
          "map sorted source");
    CHECK(suru_bounded_map_try_sorted_keys(ms, 0, 0, mso, 8) == SURU_BND_OK &&
          suru_bounded_list_int_try_len(mso, &len) == SURU_BND_OK && len == 3 &&
          suru_bounded_list_int_try_at(mso, 0, &out) == SURU_BND_OK &&
          out == 1 &&
          suru_bounded_list_int_try_at(mso, 1, &out) == SURU_BND_OK &&
          out == 2 &&
          suru_bounded_list_int_try_at(mso, 2, &out) == SURU_BND_OK &&
          out == 3, "map sorted keys ascending");
    CHECK(suru_bounded_map_try_len(ms, &len) == SURU_BND_OK && len == 3 &&
          suru_bounded_map_try_get(ms, 2, 0, &out) == SURU_BND_OK &&
          out == 20, "map sorted keys preserve source");
    CHECK(suru_bounded_map_try_sorted_keys(ms, 0, 0, mso, 2) ==
          SURU_BND_ERR_CAPACITY_EXHAUSTED, "map sorted out capacity exhausted");
    memset(mso, 0x5a, 16 + 8 * 8);
    CHECK(suru_bounded_map_try_sorted_keys(ms, 0, 0, mso, 2) ==
          SURU_BND_ERR_CAPACITY_EXHAUSTED &&
          (unsigned char)mso[0] == 0x5a, "map sorted failure preserves out");
    CHECK(suru_bounded_map_try_init(ms, 8, 0, 0) == SURU_BND_OK &&
          suru_bounded_map_try_sorted_keys(ms, 0, 0, mso, 8) == SURU_BND_OK &&
          suru_bounded_list_int_try_len(mso, &len) == SURU_BND_OK && len == 0,
          "map sorted empty source");
    CHECK(suru_bounded_map_try_init(ms, 8, 0, 1) == SURU_BND_OK &&
          suru_bounded_map_try_insert(ms, 3, 0, 1, 1) == SURU_BND_OK &&
          suru_bounded_map_try_insert(ms, 1, 0, 0, 1) == SURU_BND_OK &&
          suru_bounded_map_try_sorted_keys(ms, 0, 1, mso, 8) == SURU_BND_OK &&
          suru_bounded_list_int_try_at(mso, 0, &out) == SURU_BND_OK &&
          out == 1 &&
          suru_bounded_list_int_try_at(mso, 1, &out) == SURU_BND_OK &&
          out == 3, "map sorted Bool-valued keys");
    CHECK(suru_bounded_map_try_sorted_keys(ms, 2, 1, mso, 8) ==
          SURU_BND_ERR_INVALID_ELEMENT, "map sorted invalid flag");
    {
        _Alignas(8) unsigned char badm[16 + 8 * 16];
        long long hdr[2] = { 1, 8 };
        long long kv[2] = { 1, 2 };
        memcpy(badm, hdr, 16);
        memcpy(badm + 16, kv, 16);
        memset(mso, 0x5a, 16 + 8 * 8);
        CHECK(suru_bounded_map_try_sorted_keys(badm, 0, 1, mso, 8) ==
              SURU_BND_ERR_INVALID_ELEMENT &&
              (unsigned char)mso[0] == 0x5a,
              "map sorted rejects malformed entries without writing out");
    }

    /* Set of Int: cap 8 -> 16 + 8*8 = 80 bytes. */
    _Alignas(8) unsigned char s[16 + 8 * 8];
    _Alignas(8) unsigned char s2[16 + 8 * 8];
    CHECK(suru_bounded_set_try_init(s, 8, 0) == SURU_BND_OK, "set init");
    CHECK(suru_bounded_set_try_add(s, 3, 0) == SURU_BND_OK &&
          suru_bounded_set_try_add(s, 1, 0) == SURU_BND_OK &&
          suru_bounded_set_try_add(s, 2, 0) == SURU_BND_OK,
          "set add 3,1,2");
    CHECK(suru_bounded_set_try_add(s, 1, 0) == SURU_BND_OK,
          "set duplicate add no-op");
    CHECK(suru_bounded_set_try_len(s, &len) == SURU_BND_OK && len == 3,
          "set duplicate add preserves length");
    CHECK(suru_bounded_set_try_contains(s, 2, 0, &out) == SURU_BND_OK &&
          out == 1, "set contains 2");
    CHECK(suru_bounded_set_try_contains(s, 4, 0, &out) == SURU_BND_OK &&
          out == 0, "set contains missing");
    CHECK(suru_bounded_set_try_at(s, 0, &out) == SURU_BND_OK && out == 3,
          "set at 0 insertion order");
    CHECK(suru_bounded_set_try_at(s, 1, &out) == SURU_BND_OK && out == 1,
          "set at 1 insertion order");
    CHECK(suru_bounded_set_try_at(s, 2, &out) == SURU_BND_OK && out == 2,
          "set at 2 insertion order");
    CHECK(suru_bounded_set_try_at(s, 3, &out) == SURU_BND_ERR_BOUNDS,
          "set at out of bounds");
    CHECK(suru_bounded_set_try_discard(s, 9, 0) == SURU_BND_OK,
          "set discard absent no-op");
    CHECK(suru_bounded_set_try_len(s, &len) == SURU_BND_OK && len == 3,
          "set discard absent preserves length");
    CHECK(suru_bounded_set_try_discard(s, 3, 0) == SURU_BND_OK,
          "set discard present");
    CHECK(suru_bounded_set_try_len(s, &len) == SURU_BND_OK && len == 2,
          "set len after discard");
    CHECK(suru_bounded_set_try_at(s, 0, &out) == SURU_BND_OK && out == 1,
          "set order after discard shift");

    /* Set equality: unordered, duplicates collapsed. */
    CHECK(suru_bounded_set_try_init(s2, 8, 0) == SURU_BND_OK &&
          suru_bounded_set_try_add(s2, 2, 0) == SURU_BND_OK &&
          suru_bounded_set_try_add(s2, 1, 0) == SURU_BND_OK &&
          suru_bounded_set_try_add(s2, 2, 0) == SURU_BND_OK,
          "set2 init");
    CHECK(suru_bounded_set_try_equal(s, s2, 0, &eq) == SURU_BND_OK && eq == 1,
          "set equal unordered");
    CHECK(suru_bounded_set_try_add(s2, 5, 0) == SURU_BND_OK &&
          suru_bounded_set_try_equal(s, s2, 0, &eq) == SURU_BND_OK && eq == 0,
          "set equal different length");

    /* Set algebra union/intersection/difference preserve order and caps. */
    _Alignas(8) unsigned char a[16 + 8 * 8];
    _Alignas(8) unsigned char b[16 + 8 * 8];
    _Alignas(8) unsigned char o[16 + 16 * 8];
    CHECK(suru_bounded_set_try_init(a, 8, 0) == SURU_BND_OK &&
          suru_bounded_set_try_add(a, 3, 0) == SURU_BND_OK &&
          suru_bounded_set_try_add(a, 1, 0) == SURU_BND_OK &&
          suru_bounded_set_try_add(a, 2, 0) == SURU_BND_OK,
          "set a");
    CHECK(suru_bounded_set_try_init(b, 8, 0) == SURU_BND_OK &&
          suru_bounded_set_try_add(b, 2, 0) == SURU_BND_OK &&
          suru_bounded_set_try_add(b, 4, 0) == SURU_BND_OK,
          "set b");
    CHECK(suru_bounded_set_try_union(a, b, 0, o, 8) == SURU_BND_OK &&
          suru_bounded_set_try_len(o, &len) == SURU_BND_OK && len == 4,
          "set union len");
    CHECK(suru_bounded_set_try_at(o, 0, &out) == SURU_BND_OK && out == 3 &&
          suru_bounded_set_try_at(o, 1, &out) == SURU_BND_OK && out == 1 &&
          suru_bounded_set_try_at(o, 2, &out) == SURU_BND_OK && out == 2 &&
          suru_bounded_set_try_at(o, 3, &out) == SURU_BND_OK && out == 4,
          "set union order");
    CHECK(suru_bounded_set_try_intersection(a, b, 0, o, 8) == SURU_BND_OK &&
          suru_bounded_set_try_len(o, &len) == SURU_BND_OK && len == 1 &&
          suru_bounded_set_try_at(o, 0, &out) == SURU_BND_OK && out == 2,
          "set intersection order");
    CHECK(suru_bounded_set_try_difference(a, b, 0, o, 8) == SURU_BND_OK &&
          suru_bounded_set_try_len(o, &len) == SURU_BND_OK && len == 2 &&
          suru_bounded_set_try_at(o, 0, &out) == SURU_BND_OK && out == 3 &&
          suru_bounded_set_try_at(o, 1, &out) == SURU_BND_OK && out == 1,
          "set difference order");
    /* Result capacity too small: fail before overwriting header. */
    _Alignas(8) unsigned char tiny[16 + 2 * 8];
    CHECK(suru_bounded_set_try_init(tiny, 2, 0) == SURU_BND_OK &&
          suru_bounded_set_try_union(a, b, 0, tiny, 2) ==
              SURU_BND_ERR_CAPACITY_EXHAUSTED,
          "set union out capacity exhausted");
    CHECK(suru_bounded_set_try_len(tiny, &len) == SURU_BND_OK && len == 0,
          "set union failed algebra preserves out header");

    /* Sorted set views: ascending Int and Bool. */
    _Alignas(8) unsigned char so[16 + 8 * 8];
    CHECK(suru_bounded_set_try_sorted(a, 0, so, 8) == SURU_BND_OK &&
          suru_bounded_set_try_len(so, &len) == SURU_BND_OK && len == 3,
          "set sorted len");
    CHECK(suru_bounded_set_try_at(so, 0, &out) == SURU_BND_OK && out == 1 &&
          suru_bounded_set_try_at(so, 1, &out) == SURU_BND_OK && out == 2 &&
          suru_bounded_set_try_at(so, 2, &out) == SURU_BND_OK && out == 3,
          "set sorted ascending");
    _Alignas(8) unsigned char sb[16 + 8 * 8];
    _Alignas(8) unsigned char sbo[16 + 8 * 8];
    CHECK(suru_bounded_set_try_init(sb, 8, 1) == SURU_BND_OK &&
          suru_bounded_set_try_add(sb, 1, 1) == SURU_BND_OK &&
          suru_bounded_set_try_add(sb, 0, 1) == SURU_BND_OK,
          "set bool init");
    CHECK(suru_bounded_set_try_add(sb, 2, 1) == SURU_BND_ERR_INVALID_ELEMENT,
          "set bool rejects non-canonical");
    CHECK(suru_bounded_set_try_sorted(sb, 1, sbo, 8) == SURU_BND_OK &&
          suru_bounded_set_try_len(sbo, &len) == SURU_BND_OK && len == 2 &&
          suru_bounded_set_try_at(sbo, 0, &out) == SURU_BND_OK && out == 0 &&
          suru_bounded_set_try_at(sbo, 1, &out) == SURU_BND_OK && out == 1,
          "set bool sorted false then true");

    /* Set capacity exhaustion and validation failures preserve state. */
    _Alignas(8) unsigned char smalls[16 + 2 * 8];
    CHECK(suru_bounded_set_try_init(smalls, 2, 0) == SURU_BND_OK &&
          suru_bounded_set_try_add(smalls, 1, 0) == SURU_BND_OK &&
          suru_bounded_set_try_add(smalls, 2, 0) == SURU_BND_OK,
          "set fill cap 2");
    CHECK(suru_bounded_set_try_add(smalls, 3, 0) ==
          SURU_BND_ERR_CAPACITY_EXHAUSTED, "set capacity exhausted");
    CHECK(suru_bounded_set_try_len(smalls, &len) == SURU_BND_OK && len == 2 &&
          suru_bounded_set_try_at(smalls, 0, &out) == SURU_BND_OK && out == 1,
          "set capacity failure preserves state");

    /* Invalid headers and null storage. */
    CHECK(suru_bounded_map_try_len(NULL, &len) == SURU_BND_ERR_INVALID_ACCESS,
          "map null storage");
    CHECK(suru_bounded_set_try_len(NULL, &len) == SURU_BND_ERR_INVALID_ACCESS,
          "set null storage");
    {
        _Alignas(8) unsigned char bad[16 + 8 * 8];
        long long bad_cap = 1048577;
        long long zero = 0;
        memcpy(bad, &zero, 8);
        memcpy(bad + 8, &bad_cap, 8);
        CHECK(suru_bounded_map_try_len(bad, &len) ==
              SURU_BND_ERR_INVALID_CAPACITY, "map invalid cap");
        CHECK(suru_bounded_set_try_len(bad, &len) ==
              SURU_BND_ERR_INVALID_CAPACITY, "set invalid cap");
        long long bad_len = 2, cap8 = 8;
        memcpy(bad, &bad_len, 8);
        memcpy(bad + 8, &cap8, 8);
        CHECK(suru_bounded_set_try_add(bad, 1, 0) == SURU_BND_OK,
              "set add on synthesized header");
    }
    return failures;
}

int main(void) {
    test_capacity_arithmetic();
    test_regions();
    test_list_fixed();
    test_list_bool();
    test_bounded_text();
    test_bounded_list_text();
    test_bounded_map_set();
    printf("bounded runtime: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
