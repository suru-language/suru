/* SURU 0.19 bounded List of Text runtime (allocation-free).
 * Raw descriptor-storage operations at the narrow C runtime boundary.
 * No malloc/calloc/realloc/free/legacy Text or List runtime is used. */
#include "bounded_list_text.h"
#include "bounded_runtime.h"

#include <string.h>

#define BND_LT_MAX_CAP 1048576LL
#define BND_LT_HDR_BYTES 16
#define BND_LT_ELT_BYTES 40

_Static_assert(sizeof(SuruBoundedText) == BND_LT_ELT_BYTES,
               "bounded Text descriptor must be 40 bytes");
_Static_assert(_Alignof(SuruBoundedText) == 8,
               "bounded Text descriptor must be 8-byte aligned");

static void bnd_lt_read_hdr(const void *storage, long long *len,
                            long long *cap) {
    const unsigned char *p = (const unsigned char *)storage;
    memcpy(len, p, sizeof(long long));
    memcpy(cap, p + 8, sizeof(long long));
}

static void bnd_lt_write_hdr(void *storage, long long len, long long cap) {
    unsigned char *p = (unsigned char *)storage;
    memcpy(p, &len, sizeof(long long));
    memcpy(p + 8, &cap, sizeof(long long));
}

static const unsigned char *bnd_lt_elt(const void *storage, long long i) {
    return (const unsigned char *)storage + BND_LT_HDR_BYTES +
           (size_t)i * BND_LT_ELT_BYTES;
}

static unsigned char *bnd_lt_elt_mut(void *storage, long long i) {
    return (unsigned char *)storage + BND_LT_HDR_BYTES +
           (size_t)i * BND_LT_ELT_BYTES;
}

static int bnd_lt_validate(const void *storage, long long *len_out,
                           long long *cap_out) {
    if (!storage) return SURU_BND_ERR_INVALID_ACCESS;
    long long len = 0, cap = 0;
    bnd_lt_read_hdr(storage, &len, &cap);
    if (cap < 0 || cap > BND_LT_MAX_CAP) return SURU_BND_ERR_INVALID_CAPACITY;
    if (len < 0 || len > cap) return SURU_BND_ERR_INVALID_ELEMENT;
    if (len_out) *len_out = len;
    if (cap_out) *cap_out = cap;
    return SURU_BND_OK;
}

int suru_bounded_list_text_try_init(void *storage, long long cap,
                                    const SuruBoundedText *values,
                                    long long count) {
    if (!storage) return SURU_BND_ERR_INVALID_ACCESS;
    if (cap < 0 || cap > BND_LT_MAX_CAP) return SURU_BND_ERR_INVALID_CAPACITY;
    if (count < 0 || count > cap) return SURU_BND_ERR_INVALID_CAPACITY;
    if (count > 0 && !values) return SURU_BND_ERR_INVALID_ACCESS;
    /* Validate every element before writing anything into the list. */
    for (long long i = 0; i < count; i++) {
        int st = suru_bounded_text_try_validate_full(&values[i]);
        if (st != SURU_BND_OK) return st;
    }
    for (long long i = 0; i < count; i++)
        memcpy(bnd_lt_elt_mut(storage, i), &values[i], sizeof(values[i]));
    bnd_lt_write_hdr(storage, count, cap);
    return SURU_BND_OK;
}

int suru_bounded_list_text_try_len(const void *storage, long long *out) {
    long long len = 0, cap = 0;
    int st = bnd_lt_validate(storage, &len, &cap);
    if (st != SURU_BND_OK) return st;
    if (out) *out = len;
    return SURU_BND_OK;
}

int suru_bounded_list_text_try_at(const void *storage, long long index,
                                  SuruBoundedText *out) {
    if (out) memset(out, 0, sizeof(*out));
    long long len = 0, cap = 0;
    int st = bnd_lt_validate(storage, &len, &cap);
    if (st != SURU_BND_OK) return st;
    if (!out) return SURU_BND_ERR_INVALID_ACCESS;
    if (index < 0 || index >= len) return SURU_BND_ERR_BOUNDS;
    SuruBoundedText tmp;
    memcpy(&tmp, bnd_lt_elt(storage, index), sizeof(tmp));
    st = suru_bounded_text_try_validate_full(&tmp);
    if (st != SURU_BND_OK) return st;
    *out = tmp;
    return SURU_BND_OK;
}

int suru_bounded_list_text_try_append(void *storage,
                                      const SuruBoundedText *value) {
    long long len = 0, cap = 0;
    int st = bnd_lt_validate(storage, &len, &cap);
    if (st != SURU_BND_OK) return st;
    if (!value) return SURU_BND_ERR_INVALID_ACCESS;
    SuruBoundedText tmp;
    memcpy(&tmp, value, sizeof(tmp));
    st = suru_bounded_text_try_validate_full(&tmp);
    if (st != SURU_BND_OK) return st;
    if (len >= cap) return SURU_BND_ERR_CAPACITY_EXHAUSTED;
    memcpy(bnd_lt_elt_mut(storage, len), &tmp, sizeof(tmp));
    bnd_lt_write_hdr(storage, len + 1, cap);
    return SURU_BND_OK;
}

int suru_bounded_list_text_try_replace(void *storage, long long index,
                                       const SuruBoundedText *value) {
    long long len = 0, cap = 0;
    int st = bnd_lt_validate(storage, &len, &cap);
    if (st != SURU_BND_OK) return st;
    if (index < 0 || index >= len) return SURU_BND_ERR_BOUNDS;
    if (!value) return SURU_BND_ERR_INVALID_ACCESS;
    SuruBoundedText tmp;
    memcpy(&tmp, value, sizeof(tmp));
    st = suru_bounded_text_try_validate_full(&tmp);
    if (st != SURU_BND_OK) return st;
    memcpy(bnd_lt_elt_mut(storage, index), &tmp, sizeof(tmp));
    return SURU_BND_OK;
}

int suru_bounded_list_text_try_remove(void *storage, long long index) {
    long long len = 0, cap = 0;
    int st = bnd_lt_validate(storage, &len, &cap);
    if (st != SURU_BND_OK) return st;
    if (index < 0 || index >= len) return SURU_BND_ERR_BOUNDS;
    for (long long i = index; i + 1 < len; i++)
        memcpy(bnd_lt_elt_mut(storage, i), bnd_lt_elt(storage, i + 1),
               BND_LT_ELT_BYTES);
    memset(bnd_lt_elt_mut(storage, len - 1), 0, BND_LT_ELT_BYTES);
    bnd_lt_write_hdr(storage, len - 1, cap);
    return SURU_BND_OK;
}

int suru_bounded_list_text_try_equal(const void *a, const void *b,
                                     long long *out) {
    if (out) *out = 0;
    long long la = 0, ca = 0, lb = 0, cb = 0;
    int st = bnd_lt_validate(a, &la, &ca);
    if (st != SURU_BND_OK) return st;
    st = bnd_lt_validate(b, &lb, &cb);
    if (st != SURU_BND_OK) return st;
    long long n = la > lb ? la : lb;
    for (long long i = 0; i < n; i++) {
        SuruBoundedText e;
        if (i < la) {
            memcpy(&e, bnd_lt_elt(a, i), sizeof(e));
            st = suru_bounded_text_try_validate_full(&e);
            if (st != SURU_BND_OK) return st;
        }
        if (i < lb) {
            memcpy(&e, bnd_lt_elt(b, i), sizeof(e));
            st = suru_bounded_text_try_validate_full(&e);
            if (st != SURU_BND_OK) return st;
        }
    }
    if (la != lb) return SURU_BND_OK;
    for (long long i = 0; i < la; i++) {
        SuruBoundedText ea, eb;
        memcpy(&ea, bnd_lt_elt(a, i), sizeof(ea));
        memcpy(&eb, bnd_lt_elt(b, i), sizeof(eb));
        if (ea.byte_len != eb.byte_len ||
            (ea.byte_len > 0 &&
             memcmp(ea.bytes, eb.bytes, (size_t)ea.byte_len) != 0))
            return SURU_BND_OK;
    }
    if (out) *out = 1;
    return SURU_BND_OK;
}

void suru_bounded_list_text_init(void *storage, long long cap,
                                 const SuruBoundedText *values,
                                 long long count) {
    int st = suru_bounded_list_text_try_init(storage, cap, values, count);
    if (st != SURU_BND_OK) suru_bounded_fail(st);
}

long long suru_bounded_list_text_len(const void *storage) {
    long long out = 0;
    int st = suru_bounded_list_text_try_len(storage, &out);
    if (st != SURU_BND_OK) suru_bounded_fail(st);
    return out;
}

void suru_bounded_list_text_at(const void *storage, long long index,
                               SuruBoundedText *out) {
    int st = suru_bounded_list_text_try_at(storage, index, out);
    if (st != SURU_BND_OK) suru_bounded_fail(st);
}

void suru_bounded_list_text_append(void *storage,
                                   const SuruBoundedText *value) {
    int st = suru_bounded_list_text_try_append(storage, value);
    if (st != SURU_BND_OK) suru_bounded_fail(st);
}

void suru_bounded_list_text_replace(void *storage, long long index,
                                    const SuruBoundedText *value) {
    int st = suru_bounded_list_text_try_replace(storage, index, value);
    if (st != SURU_BND_OK) suru_bounded_fail(st);
}

void suru_bounded_list_text_remove(void *storage, long long index) {
    int st = suru_bounded_list_text_try_remove(storage, index);
    if (st != SURU_BND_OK) suru_bounded_fail(st);
}

long long suru_bounded_list_text_equal(const void *a, const void *b) {
    long long out = 0;
    int st = suru_bounded_list_text_try_equal(a, b, &out);
    if (st != SURU_BND_OK) suru_bounded_fail(st);
    return out;
}
