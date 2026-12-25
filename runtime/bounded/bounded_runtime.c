/* SURU 0.15 bounded-memory runtime (allocation-free).
 * Raw storage/region/list operations are a small trusted C boundary; the
 * compiler ownership/provenance analysis and backend lowering are SURU/C
 * compiler logic. No malloc/calloc/realloc/free is used here. */
#include "bounded_runtime.h"

#include <stdint.h>
#include <stddef.h>

#define BND_MAX_LIST_CAP 1048576LL

int suru_bounded_is_power_of_two(size_t v) {
    return v != 0 && (v & (v - 1)) == 0;
}

int suru_bounded_checked_add(size_t a, size_t b, size_t *out) {
    if (a > SIZE_MAX - b) return SURU_BND_ERR_CAPACITY_OVERFLOW;
    if (out) *out = a + b;
    return SURU_BND_OK;
}

int suru_bounded_checked_mul(size_t a, size_t b, size_t *out) {
    if (a != 0 && b > SIZE_MAX / a) return SURU_BND_ERR_CAPACITY_OVERFLOW;
    if (out) *out = a * b;
    return SURU_BND_OK;
}

int suru_bounded_checked_align(size_t offset, size_t align, size_t *out) {
    if (!suru_bounded_is_power_of_two(align)) return SURU_BND_ERR_ALIGNMENT;
    size_t mask = align - 1;
    if (offset > SIZE_MAX - mask) return SURU_BND_ERR_CAPACITY_OVERFLOW;
    if (out) *out = (offset + mask) & ~mask;
    return SURU_BND_OK;
}

/* ---------------- regions ---------------- */

int suru_bounded_region_validate(const SuruBoundedRegion *region) {
    if (!region || !region->base || !region->alive) return SURU_BND_ERR_REGION_LIFETIME;
    if (!suru_bounded_is_power_of_two(region->align)) return SURU_BND_ERR_ALIGNMENT;
    if (region->used > region->capacity) return SURU_BND_ERR_REGION_INVALID_ACCESS;
    return SURU_BND_OK;
}

int suru_bounded_region_init(SuruBoundedRegion *region, void *base,
                             size_t capacity, size_t align) {
    if (!region) return SURU_BND_ERR_REGION_INVALID_ACCESS;
    region->base = NULL;
    region->capacity = 0;
    region->used = 0;
    region->align = 0;
    region->alive = 0;
    if (!base) return SURU_BND_ERR_REGION_INVALID_ACCESS;
    if (!suru_bounded_is_power_of_two(align)) return SURU_BND_ERR_ALIGNMENT;
    if (((uintptr_t)base % align) != 0) return SURU_BND_ERR_ALIGNMENT;
    region->base = (unsigned char *)base;
    region->capacity = capacity;
    region->align = align;
    region->used = 0;
    region->alive = 1;
    return SURU_BND_OK;
}

int suru_bounded_region_alloc(SuruBoundedRegion *region, size_t size,
                              size_t align, void **out) {
    if (out) *out = NULL;
    int st = suru_bounded_region_validate(region);
    if (st != SURU_BND_OK) return st;
    if (!suru_bounded_is_power_of_two(align)) return SURU_BND_ERR_ALIGNMENT;
    size_t start = 0;
    st = suru_bounded_checked_align(region->used, align, &start);
    if (st != SURU_BND_OK) return st;
    size_t end = 0;
    st = suru_bounded_checked_add(start, size, &end);
    if (st != SURU_BND_OK) return st;
    if (end > region->capacity) return SURU_BND_ERR_REGION_EXHAUSTED;
    if (out) *out = region->base + start;
    region->used = end;
    return SURU_BND_OK;
}

int suru_bounded_region_reset(SuruBoundedRegion *region) {
    int st = suru_bounded_region_validate(region);
    if (st != SURU_BND_OK) return st;
    region->used = 0;
    return SURU_BND_OK;
}

int suru_bounded_region_destroy(SuruBoundedRegion *region) {
    if (!region) return SURU_BND_ERR_REGION_INVALID_ACCESS;
    if (!region->alive) return SURU_BND_ERR_REGION_LIFETIME;
    region->alive = 0;
    region->used = 0;
    return SURU_BND_OK;
}

/* ---------------- fixed-capacity List of Int ---------------- */

static long long *bnd_hdr(void *storage) { return (long long *)storage; }
static const long long *bnd_chdr(const void *storage) {
    return (const long long *)storage;
}

static int bnd_list_validate(const void *storage, const long long **data,
                             long long *len, long long *cap) {
    if (!storage) return SURU_BND_ERR_INVALID_ACCESS;
    const long long *h = bnd_chdr(storage);
    long long l = h[0];
    long long c = h[1];
    if (c < 0 || c > BND_MAX_LIST_CAP) return SURU_BND_ERR_INVALID_CAPACITY;
    if (l < 0 || l > c) return SURU_BND_ERR_INVALID_ACCESS;
    if (data) *data = h + 2;
    if (len) *len = l;
    if (cap) *cap = c;
    return SURU_BND_OK;
}

int suru_bounded_list_int_try_init(void *storage, long long cap,
                                   const long long *values, long long count) {
    if (!storage) return SURU_BND_ERR_INVALID_ACCESS;
    if (cap < 0 || cap > BND_MAX_LIST_CAP) return SURU_BND_ERR_INVALID_CAPACITY;
    if (count < 0 || count > cap) return SURU_BND_ERR_CAPACITY_EXHAUSTED;
    if (count > 0 && !values) return SURU_BND_ERR_INVALID_ACCESS;
    long long *h = bnd_hdr(storage);
    h[0] = count;
    h[1] = cap;
    for (long long i = 0; i < count; i++) h[2 + i] = values[i];
    return SURU_BND_OK;
}

int suru_bounded_list_int_try_len(const void *storage, long long *out) {
    const long long *data = NULL;
    long long len = 0, cap = 0;
    int st = bnd_list_validate(storage, &data, &len, &cap);
    if (st != SURU_BND_OK) return st;
    if (out) *out = len;
    return SURU_BND_OK;
}

int suru_bounded_list_int_try_at(const void *storage, long long index,
                                 long long *out) {
    const long long *data = NULL;
    long long len = 0, cap = 0;
    int st = bnd_list_validate(storage, &data, &len, &cap);
    if (st != SURU_BND_OK) return st;
    if (index < 0 || index >= len) return SURU_BND_ERR_BOUNDS;
    if (out) *out = data[index];
    return SURU_BND_OK;
}

int suru_bounded_list_int_try_replace(void *storage, long long index,
                                      long long value) {
    const long long *data = NULL;
    long long len = 0, cap = 0;
    int st = bnd_list_validate(storage, &data, &len, &cap);
    if (st != SURU_BND_OK) return st;
    if (index < 0 || index >= len) return SURU_BND_ERR_BOUNDS;
    bnd_hdr(storage)[2 + index] = value;
    return SURU_BND_OK;
}

int suru_bounded_list_int_try_append(void *storage, long long value) {
    const long long *data = NULL;
    long long len = 0, cap = 0;
    int st = bnd_list_validate(storage, &data, &len, &cap);
    if (st != SURU_BND_OK) return st;
    if (len >= cap) return SURU_BND_ERR_CAPACITY_EXHAUSTED;
    bnd_hdr(storage)[2 + len] = value;
    bnd_hdr(storage)[0] = len + 1;
    return SURU_BND_OK;
}

int suru_bounded_list_int_try_remove(void *storage, long long index) {
    const long long *data = NULL;
    long long len = 0, cap = 0;
    int st = bnd_list_validate(storage, &data, &len, &cap);
    if (st != SURU_BND_OK) return st;
    if (index < 0 || index >= len) return SURU_BND_ERR_BOUNDS;
    long long *h = bnd_hdr(storage);
    for (long long i = index; i + 1 < len; i++) h[2 + i] = h[2 + i + 1];
    h[0] = len - 1;
    return SURU_BND_OK;
}

/* Strict wrappers used by generated bounded code. */
void suru_bounded_list_int_init(void *storage, long long cap,
                                const long long *values, long long count) {
    int st = suru_bounded_list_int_try_init(storage, cap, values, count);
    if (st != SURU_BND_OK) suru_bounded_fail(st);
}

long long suru_bounded_list_int_len(const void *storage) {
    long long out = 0;
    int st = suru_bounded_list_int_try_len(storage, &out);
    if (st != SURU_BND_OK) suru_bounded_fail(st);
    return out;
}

long long suru_bounded_list_int_at(const void *storage, long long index) {
    long long out = 0;
    int st = suru_bounded_list_int_try_at(storage, index, &out);
    if (st != SURU_BND_OK) suru_bounded_fail(st);
    return out;
}

void suru_bounded_list_int_replace(void *storage, long long index,
                                   long long value) {
    int st = suru_bounded_list_int_try_replace(storage, index, value);
    if (st != SURU_BND_OK) suru_bounded_fail(st);
}

void suru_bounded_list_int_append(void *storage, long long value) {
    int st = suru_bounded_list_int_try_append(storage, value);
    if (st != SURU_BND_OK) suru_bounded_fail(st);
}

void suru_bounded_list_int_remove(void *storage, long long index) {
    int st = suru_bounded_list_int_try_remove(storage, index);
    if (st != SURU_BND_OK) suru_bounded_fail(st);
}

/* ---------------- fixed-capacity List of Bool ---------------- */

static int bnd_bool_value(long long value) {
    return value == 0 || value == 1;
}

int suru_bounded_list_bool_try_init(void *storage, long long cap,
                                    const long long *values, long long count) {
    if (!storage) return SURU_BND_ERR_INVALID_ACCESS;
    if (cap < 0 || cap > BND_MAX_LIST_CAP) return SURU_BND_ERR_INVALID_CAPACITY;
    if (count < 0 || count > cap) return SURU_BND_ERR_CAPACITY_EXHAUSTED;
    if (count > 0 && !values) return SURU_BND_ERR_INVALID_ACCESS;
    for (long long i = 0; i < count; i++)
        if (!bnd_bool_value(values[i])) return SURU_BND_ERR_INVALID_ELEMENT;
    long long *h = bnd_hdr(storage);
    h[0] = count;
    h[1] = cap;
    for (long long i = 0; i < count; i++) h[2 + i] = values[i];
    return SURU_BND_OK;
}

int suru_bounded_list_bool_try_len(const void *storage, long long *out) {
    const long long *data = NULL;
    long long len = 0, cap = 0;
    int st = bnd_list_validate(storage, &data, &len, &cap);
    if (st != SURU_BND_OK) return st;
    if (out) *out = len;
    return SURU_BND_OK;
}

int suru_bounded_list_bool_try_at(const void *storage, long long index,
                                  long long *out) {
    const long long *data = NULL;
    long long len = 0, cap = 0;
    int st = bnd_list_validate(storage, &data, &len, &cap);
    if (st != SURU_BND_OK) return st;
    if (index < 0 || index >= len) return SURU_BND_ERR_BOUNDS;
    if (!bnd_bool_value(data[index])) return SURU_BND_ERR_INVALID_ELEMENT;
    if (out) *out = data[index];
    return SURU_BND_OK;
}

int suru_bounded_list_bool_try_replace(void *storage, long long index,
                                       long long value) {
    const long long *data = NULL;
    long long len = 0, cap = 0;
    int st = bnd_list_validate(storage, &data, &len, &cap);
    if (st != SURU_BND_OK) return st;
    if (!bnd_bool_value(value)) return SURU_BND_ERR_INVALID_ELEMENT;
    if (index < 0 || index >= len) return SURU_BND_ERR_BOUNDS;
    bnd_hdr(storage)[2 + index] = value;
    return SURU_BND_OK;
}

int suru_bounded_list_bool_try_append(void *storage, long long value) {
    const long long *data = NULL;
    long long len = 0, cap = 0;
    int st = bnd_list_validate(storage, &data, &len, &cap);
    if (st != SURU_BND_OK) return st;
    if (!bnd_bool_value(value)) return SURU_BND_ERR_INVALID_ELEMENT;
    if (len >= cap) return SURU_BND_ERR_CAPACITY_EXHAUSTED;
    bnd_hdr(storage)[2 + len] = value;
    bnd_hdr(storage)[0] = len + 1;
    return SURU_BND_OK;
}

int suru_bounded_list_bool_try_remove(void *storage, long long index) {
    const long long *data = NULL;
    long long len = 0, cap = 0;
    int st = bnd_list_validate(storage, &data, &len, &cap);
    if (st != SURU_BND_OK) return st;
    if (index < 0 || index >= len) return SURU_BND_ERR_BOUNDS;
    long long *h = bnd_hdr(storage);
    for (long long i = index; i + 1 < len; i++) h[2 + i] = h[2 + i + 1];
    h[0] = len - 1;
    return SURU_BND_OK;
}

void suru_bounded_list_bool_init(void *storage, long long cap,
                                 const long long *values, long long count) {
    int st = suru_bounded_list_bool_try_init(storage, cap, values, count);
    if (st != SURU_BND_OK) suru_bounded_fail(st);
}

long long suru_bounded_list_bool_len(const void *storage) {
    long long out = 0;
    int st = suru_bounded_list_bool_try_len(storage, &out);
    if (st != SURU_BND_OK) suru_bounded_fail(st);
    return out;
}

long long suru_bounded_list_bool_at(const void *storage, long long index) {
    long long out = 0;
    int st = suru_bounded_list_bool_try_at(storage, index, &out);
    if (st != SURU_BND_OK) suru_bounded_fail(st);
    return out;
}

void suru_bounded_list_bool_replace(void *storage, long long index,
                                    long long value) {
    int st = suru_bounded_list_bool_try_replace(storage, index, value);
    if (st != SURU_BND_OK) suru_bounded_fail(st);
}

void suru_bounded_list_bool_append(void *storage, long long value) {
    int st = suru_bounded_list_bool_try_append(storage, value);
    if (st != SURU_BND_OK) suru_bounded_fail(st);
}

void suru_bounded_list_bool_remove(void *storage, long long index) {
    int st = suru_bounded_list_bool_try_remove(storage, index);
    if (st != SURU_BND_OK) suru_bounded_fail(st);
}
