/* SURU 0.17 bounded Text runtime (allocation-free).
 * Raw descriptor/UTF-8 operations are a narrow C platform/runtime boundary;
 * compiler provenance/lifetime verification and backends are SURU/C compiler
 * logic. No malloc/calloc/realloc/free/legacy Text runtime is used. */
#include "bounded_text.h"
#include "bounded_runtime.h"

#include <limits.h>
#include <stdint.h>
#include <string.h>

#define BND_TEXT_MAX_CAP 1048576LL

/* Match legacy utf8_sequence_length rules; returns 0 if invalid/truncated. */
static int bnd_utf8_seq(const unsigned char *s, size_t rem, size_t *seq_out) {
    if (!s || rem == 0) return 0;
    unsigned char c = s[0];
    if (c < 0x80) { *seq_out = 1; return 1; }
    size_t n;
    unsigned int cp;
    if ((c & 0xE0) == 0xC0) { n = 2; cp = c & 0x1F; }
    else if ((c & 0xF0) == 0xE0) { n = 3; cp = c & 0x0F; }
    else if ((c & 0xF8) == 0xF0) { n = 4; cp = c & 0x07; }
    else return 0;
    if (n > rem) return 0;
    for (size_t i = 1; i < n; i++) {
        if ((s[i] & 0xC0) != 0x80) return 0;
        cp = (cp << 6) | (s[i] & 0x3F);
    }
    if ((n == 2 && cp < 0x80) || (n == 3 && cp < 0x800) ||
        (n == 4 && cp < 0x10000)) return 0;
    if (cp >= 0xD800 && cp <= 0xDFFF) return 0;
    if (cp > 0x10FFFF) return 0;
    *seq_out = n;
    return 1;
}

static int bnd_text_basic_valid(const SuruBoundedText *t) {
    if (!t) return 0;
    if (t->byte_len < 0 || t->byte_len > BND_TEXT_MAX_CAP) return 0;
    if (t->scalar_len < 0 || t->scalar_len > t->byte_len) return 0;
    if (t->capacity < 0 || t->capacity > BND_TEXT_MAX_CAP) return 0;
    if (t->kind < 1 || t->kind > 3) return 0;
    if (t->byte_len > 0 && !t->bytes) return 0;
    if (t->kind == 2 && t->capacity < t->byte_len) return 0;
    if (t->kind != 2 && t->capacity != 0) return 0;
    return 1;
}

int suru_bounded_text_try_validate(const SuruBoundedText *t) {
    if (!bnd_text_basic_valid(t)) return SURU_BND_ERR_INVALID_TEXT;
    return SURU_BND_OK;
}

/* Full validation used by bounded collection element insertion: field
 * invariants plus strict UTF-8 scanning and scalar/byte length agreement. */
int suru_bounded_text_try_validate_full(const SuruBoundedText *t) {
    int st = suru_bounded_text_try_validate(t);
    if (st != SURU_BND_OK) return st;
    size_t off = 0;
    long long scalars = 0;
    while (off < (size_t)t->byte_len) {
        size_t seq = 0;
        if (!bnd_utf8_seq(t->bytes + off, (size_t)t->byte_len - off, &seq))
            return SURU_BND_ERR_INVALID_UTF8;
        off += seq;
        scalars++;
    }
    if (scalars != t->scalar_len) return SURU_BND_ERR_INVALID_TEXT;
    return SURU_BND_OK;
}

int suru_bounded_text_try_len(const SuruBoundedText *t, long long *out) {
    int st = suru_bounded_text_try_validate(t);
    if (st != SURU_BND_OK) return st;
    if (out) *out = t->scalar_len;
    return SURU_BND_OK;
}

int suru_bounded_text_try_byte_len(const SuruBoundedText *t, long long *out) {
    int st = suru_bounded_text_try_validate(t);
    if (st != SURU_BND_OK) return st;
    if (out) *out = t->byte_len;
    return SURU_BND_OK;
}

int suru_bounded_text_try_at(const SuruBoundedText *t, long long index,
                             SuruBoundedText *out) {
    if (out) memset(out, 0, sizeof(*out));
    int st = suru_bounded_text_try_validate(t);
    if (st != SURU_BND_OK) return st;
    if (!out) return SURU_BND_ERR_INVALID_ACCESS;
    if (index < 0) return SURU_BND_ERR_TEXT_INDEX;
    size_t off = 0;
    long long cp = 0;
    while (off < (size_t)t->byte_len) {
        size_t seq = 0;
        if (!bnd_utf8_seq(t->bytes + off, (size_t)t->byte_len - off, &seq))
            return SURU_BND_ERR_INVALID_UTF8;
        if (cp == index) {
            out->bytes = t->bytes + off;
            out->byte_len = (long long)seq;
            out->scalar_len = 1;
            out->capacity = 0;
            out->kind = 3;
            return SURU_BND_OK;
        }
        off += seq;
        cp++;
    }
    return SURU_BND_ERR_TEXT_INDEX;
}

int suru_bounded_text_try_char_at_byte(const SuruBoundedText *t,
                                       long long offset,
                                       SuruBoundedText *out) {
    if (out) memset(out, 0, sizeof(*out));
    int st = suru_bounded_text_try_validate(t);
    if (st != SURU_BND_OK) return st;
    if (!out) return SURU_BND_ERR_INVALID_ACCESS;
    if (offset < 0 || offset >= t->byte_len) return SURU_BND_ERR_TEXT_INDEX;
    size_t seq = 0;
    if (!bnd_utf8_seq(t->bytes + offset,
                      (size_t)(t->byte_len - offset), &seq))
        return SURU_BND_ERR_INVALID_UTF8;
    out->bytes = t->bytes + offset;
    out->byte_len = (long long)seq;
    out->scalar_len = 1;
    out->capacity = 0;
    out->kind = 3;
    return SURU_BND_OK;
}

int suru_bounded_text_try_advance(const SuruBoundedText *t, long long offset,
                                  long long *out) {
    if (out) *out = -1;
    int st = suru_bounded_text_try_validate(t);
    if (st != SURU_BND_OK) return st;
    if (offset < 0 || offset >= t->byte_len) return SURU_BND_ERR_TEXT_INDEX;
    size_t seq = 0;
    if (!bnd_utf8_seq(t->bytes + offset,
                      (size_t)(t->byte_len - offset), &seq))
        return SURU_BND_ERR_INVALID_UTF8;
    if (out) *out = offset + (long long)seq;
    return SURU_BND_OK;
}

int suru_bounded_text_try_equal(const SuruBoundedText *a,
                                const SuruBoundedText *b, long long *out) {
    int st = suru_bounded_text_try_validate(a);
    if (st != SURU_BND_OK) return st;
    st = suru_bounded_text_try_validate(b);
    if (st != SURU_BND_OK) return st;
    long long eq = (a->byte_len == b->byte_len &&
        (a->byte_len == 0 || memcmp(a->bytes, b->bytes,
                                    (size_t)a->byte_len) == 0));
    if (out) *out = eq;
    return SURU_BND_OK;
}

int suru_bounded_text_try_join(const SuruBoundedText *a,
                               const SuruBoundedText *b,
                               unsigned char *buf, long long cap,
                               SuruBoundedText *out) {
    if (out) memset(out, 0, sizeof(*out));
    int st = suru_bounded_text_try_validate(a);
    if (st != SURU_BND_OK) return st;
    st = suru_bounded_text_try_validate(b);
    if (st != SURU_BND_OK) return st;
    if (!out || cap < 0 || cap > BND_TEXT_MAX_CAP)
        return SURU_BND_ERR_INVALID_CAPACITY;
    if (a->byte_len > LLONG_MAX - b->byte_len ||
        a->scalar_len > LLONG_MAX - b->scalar_len)
        return SURU_BND_ERR_TEXT_CAPACITY_OVERFLOW;
    long long total = a->byte_len + b->byte_len;
    if (total > cap) return SURU_BND_ERR_TEXT_BUFFER_EXHAUSTED;
    if (total > 0 && !buf) return SURU_BND_ERR_INVALID_ACCESS;
    if (a->byte_len > 0) memcpy(buf, a->bytes, (size_t)a->byte_len);
    if (b->byte_len > 0)
        memcpy(buf + a->byte_len, b->bytes, (size_t)b->byte_len);
    out->bytes = buf;
    out->byte_len = total;
    out->scalar_len = a->scalar_len + b->scalar_len;
    out->capacity = cap;
    out->kind = 2;
    return SURU_BND_OK;
}

static int bnd_text_buf_ok(unsigned char *buf, long long cap, long long need) {
    if (cap < 0 || cap > BND_TEXT_MAX_CAP) return 0;
    if (need > cap) return 0;
    if (need > 0 && !buf) return 0;
    return 1;
}

int suru_bounded_text_try_of_int(long long value, unsigned char *buf,
                                 long long cap, SuruBoundedText *out) {
    if (out) memset(out, 0, sizeof(*out));
    char tmp[32];
    size_t pos = sizeof(tmp);
    int neg = value < 0;
    unsigned long long u = neg ? (unsigned long long)(-(value + 1)) + 1ULL
                               : (unsigned long long)value;
    if (u == 0) tmp[--pos] = '0';
    else while (u > 0) {
        tmp[--pos] = (char)('0' + (u % 10ULL));
        u /= 10ULL;
    }
    if (neg) tmp[--pos] = '-';
    long long len = (long long)(sizeof(tmp) - pos);
    if (!out || !bnd_text_buf_ok(buf, cap, len))
        return SURU_BND_ERR_TEXT_BUFFER_EXHAUSTED;
    for (long long i = 0; i < len; i++)
        buf[i] = (unsigned char)tmp[pos + (size_t)i];
    out->bytes = buf;
    out->byte_len = len;
    out->scalar_len = len;
    out->capacity = cap;
    out->kind = 2;
    return SURU_BND_OK;
}

int suru_bounded_text_try_of_bool(long long value, unsigned char *buf,
                                  long long cap, SuruBoundedText *out) {
    if (out) memset(out, 0, sizeof(*out));
    const char *s = value ? "true" : "false";
    long long len = value ? 4 : 5;
    if (!out || !bnd_text_buf_ok(buf, cap, len))
        return SURU_BND_ERR_TEXT_BUFFER_EXHAUSTED;
    for (long long i = 0; i < len; i++) buf[i] = (unsigned char)s[i];
    out->bytes = buf;
    out->byte_len = len;
    out->scalar_len = len;
    out->capacity = cap;
    out->kind = 2;
    return SURU_BND_OK;
}

/* Copy a validated descriptor into caller-provided storage (bounded function
 * Text return convention). Allocation-free; never moves backing bytes. */
int suru_bounded_text_try_copy(SuruBoundedText *dst, const SuruBoundedText *src) {
    int st = suru_bounded_text_try_validate(src);
    if (st != SURU_BND_OK) return st;
    if (!dst) return SURU_BND_ERR_INVALID_ACCESS;
    if (dst == src) return SURU_BND_OK;
    *dst = *src;
    return SURU_BND_OK;
}

/* Strict wrappers for generated bounded code. */
void suru_bounded_text_validate(const SuruBoundedText *t) {
    int st = suru_bounded_text_try_validate(t);
    if (st != SURU_BND_OK) suru_bounded_fail(st);
}

void suru_bounded_text_validate_full(const SuruBoundedText *t) {
    int st = suru_bounded_text_try_validate_full(t);
    if (st != SURU_BND_OK) suru_bounded_fail(st);
}

long long suru_bounded_text_len(const SuruBoundedText *t) {
    long long out = 0;
    int st = suru_bounded_text_try_len(t, &out);
    if (st != SURU_BND_OK) suru_bounded_fail(st);
    return out;
}

long long suru_bounded_text_byte_len(const SuruBoundedText *t) {
    long long out = 0;
    int st = suru_bounded_text_try_byte_len(t, &out);
    if (st != SURU_BND_OK) suru_bounded_fail(st);
    return out;
}

void suru_bounded_text_at(const SuruBoundedText *t, long long index,
                          SuruBoundedText *out) {
    int st = suru_bounded_text_try_at(t, index, out);
    if (st != SURU_BND_OK) suru_bounded_fail(st);
}

void suru_bounded_text_char_at_byte(const SuruBoundedText *t, long long offset,
                                    SuruBoundedText *out) {
    int st = suru_bounded_text_try_char_at_byte(t, offset, out);
    if (st != SURU_BND_OK) suru_bounded_fail(st);
}

long long suru_bounded_text_advance(const SuruBoundedText *t, long long offset) {
    long long out = 0;
    int st = suru_bounded_text_try_advance(t, offset, &out);
    if (st != SURU_BND_OK) suru_bounded_fail(st);
    return out;
}

long long suru_bounded_text_equal(const SuruBoundedText *a,
                                  const SuruBoundedText *b) {
    long long out = 0;
    int st = suru_bounded_text_try_equal(a, b, &out);
    if (st != SURU_BND_OK) suru_bounded_fail(st);
    return out;
}

void suru_bounded_text_join(const SuruBoundedText *a, const SuruBoundedText *b,
                            unsigned char *buf, long long cap,
                            SuruBoundedText *out) {
    int st = suru_bounded_text_try_join(a, b, buf, cap, out);
    if (st != SURU_BND_OK) suru_bounded_fail(st);
}

void suru_bounded_text_of_int(long long value, unsigned char *buf,
                              long long cap, SuruBoundedText *out) {
    int st = suru_bounded_text_try_of_int(value, buf, cap, out);
    if (st != SURU_BND_OK) suru_bounded_fail(st);
}

void suru_bounded_text_of_bool(long long value, unsigned char *buf,
                               long long cap, SuruBoundedText *out) {
    int st = suru_bounded_text_try_of_bool(value, buf, cap, out);
    if (st != SURU_BND_OK) suru_bounded_fail(st);
}

void suru_bounded_text_copy(SuruBoundedText *dst, const SuruBoundedText *src) {
    int st = suru_bounded_text_try_copy(dst, src);
    if (st != SURU_BND_OK) suru_bounded_fail(st);
}
