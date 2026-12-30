#ifndef SURU_BOUNDED_RUNTIME_H
#define SURU_BOUNDED_RUNTIME_H

#include <stddef.h>

/* SURU 0.15 bounded-memory runtime (internal, allocation-free).
 * Public legacy runtime ABI (suru_runtime.h) is unchanged. */

enum SuruBoundedError {
    SURU_BND_OK = 0,
    SURU_BND_ERR_CAPACITY_EXHAUSTED = 1,
    SURU_BND_ERR_BOUNDS = 2,
    SURU_BND_ERR_INVALID_CAPACITY = 3,
    SURU_BND_ERR_CAPACITY_OVERFLOW = 4,
    SURU_BND_ERR_INVALID_ACCESS = 5,
    SURU_BND_ERR_REGION_EXHAUSTED = 6,
    SURU_BND_ERR_REGION_INVALID_ACCESS = 7,
    SURU_BND_ERR_REGION_LIFETIME = 8,
    SURU_BND_ERR_ALIGNMENT = 9,
    SURU_BND_ERR_STORAGE_ESCAPE = 10,
    SURU_BND_ERR_STACK_LIMIT = 11,
    SURU_BND_ERR_UNSUPPORTED = 12,
    SURU_BND_ERR_INVALID_ELEMENT = 13,
    SURU_BND_ERR_TEXT_INDEX = 14,
    SURU_BND_ERR_TEXT_BUFFER_EXHAUSTED = 15,
    SURU_BND_ERR_INVALID_UTF8 = 16,
    SURU_BND_ERR_INVALID_TEXT = 17,
    SURU_BND_ERR_TEXT_CAPACITY_OVERFLOW = 18,
    SURU_BND_ERR_MAP_DUPLICATE_KEY = 19,
    SURU_BND_ERR_MAP_MISSING_KEY = 20
};

/* Process/platform boundary: allocation-free diagnostics and output. */
void suru_bounded_fail(int error_code);
void suru_bounded_show_int(long long value);
void suru_bounded_show_bool(int value);
void suru_bounded_runtime_init(int argc, char **argv);
void suru_bounded_runtime_shutdown(void);

/* Allocation guard (test instrumentation; no heap usage itself). */
void suru_bounded_alloc_guard_begin(void);
void suru_bounded_alloc_guard_end(void);
long long suru_bounded_alloc_guard_count(void);
void suru_bounded_alloc_note(void);

/* Checked arithmetic helpers exposed for tests/tools. */
int suru_bounded_checked_add(size_t a, size_t b, size_t *out);
int suru_bounded_checked_mul(size_t a, size_t b, size_t *out);
int suru_bounded_checked_align(size_t offset, size_t align, size_t *out);
int suru_bounded_is_power_of_two(size_t v);

/* Caller-supplied bounded region (prototype). No heap allocation. */
typedef struct SuruBoundedRegion {
    unsigned char *base;
    size_t capacity;
    size_t used;
    size_t align;
    int alive;
} SuruBoundedRegion;

int suru_bounded_region_init(SuruBoundedRegion *region, void *base,
                             size_t capacity, size_t align);
int suru_bounded_region_alloc(SuruBoundedRegion *region, size_t size,
                              size_t align, void **out);
int suru_bounded_region_reset(SuruBoundedRegion *region);
int suru_bounded_region_destroy(SuruBoundedRegion *region);
int suru_bounded_region_validate(const SuruBoundedRegion *region);

/* Fixed-capacity List of Int over caller/compiler-provided storage.
 * Layout: i64 header[2] = {len, cap}; data starts at header+2, i64[cap].
 * `try_*` functions return a SuruBoundedError and never mutate on failure;
 * non-try functions are strict generated-code entry points that call
 * suru_bounded_fail on error. */
int suru_bounded_list_int_try_init(void *storage, long long cap,
                                   const long long *values, long long count);
int suru_bounded_list_int_try_len(const void *storage, long long *out);
int suru_bounded_list_int_try_at(const void *storage, long long index,
                                 long long *out);
int suru_bounded_list_int_try_replace(void *storage, long long index,
                                      long long value);
int suru_bounded_list_int_try_append(void *storage, long long value);
int suru_bounded_list_int_try_remove(void *storage, long long index);

void suru_bounded_list_int_init(void *storage, long long cap,
                                const long long *values, long long count);
long long suru_bounded_list_int_len(const void *storage);
long long suru_bounded_list_int_at(const void *storage, long long index);
void suru_bounded_list_int_replace(void *storage, long long index,
                                  long long value);
void suru_bounded_list_int_append(void *storage, long long value);
void suru_bounded_list_int_remove(void *storage, long long index);

/* Fixed-capacity List of Bool over supplied storage. Same i64 header/data
 * layout; elements are canonical 0/1 values; non-0/1 try inputs are rejected
 * with SURU_BND_ERR_INVALID_ELEMENT. */
int suru_bounded_list_bool_try_init(void *storage, long long cap,
                                    const long long *values, long long count);
int suru_bounded_list_bool_try_len(const void *storage, long long *out);
int suru_bounded_list_bool_try_at(const void *storage, long long index,
                                  long long *out);
int suru_bounded_list_bool_try_replace(void *storage, long long index,
                                       long long value);
int suru_bounded_list_bool_try_append(void *storage, long long value);
int suru_bounded_list_bool_try_remove(void *storage, long long index);

void suru_bounded_list_bool_init(void *storage, long long cap,
                                 const long long *values, long long count);
long long suru_bounded_list_bool_len(const void *storage);
long long suru_bounded_list_bool_at(const void *storage, long long index);
void suru_bounded_list_bool_replace(void *storage, long long index,
                                    long long value);
void suru_bounded_list_bool_append(void *storage, long long value);
void suru_bounded_list_bool_remove(void *storage, long long index);

#endif /* SURU_BOUNDED_RUNTIME_H */
