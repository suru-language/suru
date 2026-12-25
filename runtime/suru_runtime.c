/*
 * suru_runtime.c - SURU C reference runtime (0.5; layered in 0.12).
 *
 * Reference-counted immutable collections (List, Set, Map) and Text, with
 * copy-on-write mutation. Containers hold tagged values and own their
 * reference-typed children. See the memory decision record.
 *
 * 0.12: the platform primitives live in runtime_platform.c and the migrated
 * public entry points are bridged in runtime_bridge.c; this file provides
 * the C reference implementations (suru_ref_*) and the remaining public
 * runtime functions. 0.13 stores Text bytes inline after the object header
 * (one allocation per Text) and adds suru_ref_text_at/suru_ref_set_sorted.
 */
#include "suru_runtime.h"
#include "runtime_platform.h"
#include "runtime_internal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <limits.h>

/* Defined in runtime_platform.c (checked_alloc/checked_free/runtime_error). */

/* ------------------------------------------------------------------ */
/*  Value and object model (layout in runtime_internal.h)             */
/* ------------------------------------------------------------------ */


static int kind_is_ref(int kind) {
    return kind == SURU_KIND_TEXT || kind == SURU_KIND_LIST ||
           kind == SURU_KIND_MAP || kind == SURU_KIND_SET;
}

static int kind_is_scalar(int kind) {
    return kind == SURU_KIND_INT || kind == SURU_KIND_BOOL;
}

#ifdef SURU_RUNTIME_DEBUG
/* Diagnostic-build lifecycle registry (not part of production semantics).
 * Detects retain/release of pointers that are no longer live; does not make
 * use-after-free memory-safe. */
static SuruObject **dbg_objects = NULL;
static size_t dbg_count = 0;
static size_t dbg_cap = 0;

static void dbg_register(SuruObject *o) {
    if (dbg_count == dbg_cap) {
        size_t ncap = dbg_cap ? dbg_cap * 2 : 64;
        SuruObject **ni = (SuruObject **)realloc(dbg_objects, ncap * sizeof(*ni));
        if (!ni) return;
        dbg_objects = ni;
        dbg_cap = ncap;
    }
    dbg_objects[dbg_count++] = o;
}

static int dbg_is_live(const SuruObject *o) {
    for (size_t i = 0; i < dbg_count; i++)
        if (dbg_objects[i] == o) return 1;
    return 0;
}

static void dbg_unregister(SuruObject *o) {
    for (size_t i = 0; i < dbg_count; i++) {
        if (dbg_objects[i] == o) {
            dbg_objects[i] = dbg_objects[dbg_count - 1];
            dbg_count--;
            return;
        }
    }
}
#endif

void suru_retain(SuruObject *o) {
    if (!o) return;
#ifdef SURU_RUNTIME_DEBUG
    if (!dbg_is_live(o))
        runtime_error(NULL, 0, "debug lifecycle: retain of a non-live object");
#endif
    if (o->refs == 0) runtime_error(NULL, 0, "retain of a dead value");
    if (o->refs == LLONG_MAX) runtime_error(NULL, 0, "retain reference count overflow");
    o->refs++;
}

void suru_release(SuruObject *o) {
    if (!o) return;
#ifdef SURU_RUNTIME_DEBUG
    if (!dbg_is_live(o))
        runtime_error(NULL, 0, "debug lifecycle: release of a non-live object");
#endif
    if (o->refs == 0) runtime_error(NULL, 0, "release of a dead value (double release)");
    if (--o->refs != 0) return;
    switch (o->obj_kind) {
        case OBJ_LIST:
        case OBJ_SET:
            for (long long i = 0; i < o->u.seq.length; i++) {
                if (kind_is_ref(o->u.seq.items[i].kind))
                    suru_release(o->u.seq.items[i].u.o);
            }
            checked_free(o->u.seq.items);
            break;
        case OBJ_MAP:
            for (long long i = 0; i < o->u.map.length; i++) {
                if (kind_is_ref(o->u.map.entries[i].key.kind))
                    suru_release(o->u.map.entries[i].key.u.o);
                if (kind_is_ref(o->u.map.entries[i].val.kind))
                    suru_release(o->u.map.entries[i].val.u.o);
            }
            checked_free(o->u.map.entries);
            checked_free(o->u.map.buckets);
            break;
        case OBJ_TEXT:
            /* Text bytes are stored inline after the SuruObject header. */
            break;
    }
#ifdef SURU_RUNTIME_DEBUG
    dbg_unregister(o);
#endif
    checked_free(o);
}

static SuruObject *object_new(int obj_kind) {
    SuruObject *o = (SuruObject *)checked_alloc(1, sizeof(SuruObject));
    memset(o, 0, sizeof(SuruObject));
    o->refs = 1;
    o->obj_kind = obj_kind;
#ifdef SURU_RUNTIME_DEBUG
    dbg_register(o);
#endif
    return o;
}

static V v_int(long long i) { V v; v.kind = SURU_KIND_INT; v.u.i = i; return v; }
static V v_bool(long long b) { V v; v.kind = SURU_KIND_BOOL; v.u.i = b ? 1 : 0; return v; }
static V v_obj(int kind, SuruObject *o) { V v; v.kind = kind; v.u.o = o; return v; }

static void v_retain(V v) { if (kind_is_ref(v.kind)) suru_retain(v.u.o); }
static void v_release(V v) { if (kind_is_ref(v.kind)) suru_release(v.u.o); }

/* ------------------------------------------------------------------ */
/*  Hashing and structural equality                                   */
/* ------------------------------------------------------------------ */
static uint64_t hash_bytes(const char *s, size_t len) {
    uint64_t h = 1469598103934665603ULL;
    for (size_t i = 0; i < len; i++) {
        h ^= (uint64_t)(unsigned char)s[i];
        h *= 1099511628211ULL;
    }
    return h;
}

static uint64_t v_hash(V v);

static uint64_t combine(uint64_t h, uint64_t x) {
    h ^= x + 0x9e3779b97f4a7c15ULL + (h << 6) + (h >> 2);
    return h;
}

static uint64_t v_hash(V v) {
    switch (v.kind) {
        case SURU_KIND_INT:  return combine(0x100, (uint64_t)v.u.i);
        case SURU_KIND_BOOL: return combine(0x200, (uint64_t)(v.u.i ? 1 : 0));
        case SURU_KIND_TEXT: return combine(0x300, v.u.o->u.text.hash);
        case SURU_KIND_LIST: {
            uint64_t h = 0x400;
            SuruObject *l = v.u.o;
            for (long long i = 0; i < l->u.seq.length; i++)
                h = combine(h, v_hash(l->u.seq.items[i]));
            return h;
        }
        case SURU_KIND_SET: {
            uint64_t h = 0x500;
            SuruObject *s = v.u.o;
            for (long long i = 0; i < s->u.seq.length; i++)
                h += v_hash(s->u.seq.items[i]);
            return combine(h, (uint64_t)s->u.seq.length);
        }
        case SURU_KIND_MAP: {
            uint64_t h = 0x600;
            SuruObject *m = v.u.o;
            for (long long i = 0; i < m->u.map.length; i++) {
                h += combine(v_hash(m->u.map.entries[i].key),
                             v_hash(m->u.map.entries[i].val));
            }
            return combine(h, (uint64_t)m->u.map.length);
        }
    }
    return 0;
}

static int object_equal(const SuruObject *a, const SuruObject *b);

static int v_equal(V a, V b) {
    if (a.kind != b.kind) return 0;
    switch (a.kind) {
        case SURU_KIND_INT:
        case SURU_KIND_BOOL:
            return a.u.i == b.u.i;
        case SURU_KIND_TEXT: {
            const SuruObject *x = a.u.o, *y = b.u.o;
            return x->u.text.len == y->u.text.len &&
                   memcmp(x->u.text.bytes, y->u.text.bytes, x->u.text.len) == 0;
        }
        case SURU_KIND_LIST:
        case SURU_KIND_SET:
        case SURU_KIND_MAP:
            return object_equal(a.u.o, b.u.o);
    }
    return 0;
}

static int seq_equal_ordered(const SuruObject *a, const SuruObject *b) {
    if (a->u.seq.length != b->u.seq.length) return 0;
    for (long long i = 0; i < a->u.seq.length; i++)
        if (!v_equal(a->u.seq.items[i], b->u.seq.items[i])) return 0;
    return 1;
}

static int seq_equal_unordered(const SuruObject *a, const SuruObject *b) {
    if (a->u.seq.length != b->u.seq.length) return 0;
    for (long long i = 0; i < a->u.seq.length; i++) {
        int found = 0;
        for (long long j = 0; j < b->u.seq.length; j++) {
            if (v_equal(a->u.seq.items[i], b->u.seq.items[j])) { found = 1; break; }
        }
        if (!found) return 0;
    }
    return 1;
}

static long long map_find_v(const SuruObject *m, V key);

static int map_equal(const SuruObject *a, const SuruObject *b) {
    if (a->u.map.length != b->u.map.length) return 0;
    for (long long i = 0; i < a->u.map.length; i++) {
        V k = a->u.map.entries[i].key;
        long long j = map_find_v(b, k);
        if (j < 0) return 0;
        if (!v_equal(a->u.map.entries[i].val, b->u.map.entries[j].val)) return 0;
    }
    return 1;
}

static int object_equal(const SuruObject *a, const SuruObject *b) {
    if (a == b) return 1;
    if (!a || !b || a->obj_kind != b->obj_kind) return 0;
    switch (a->obj_kind) {
        case OBJ_TEXT:
            return a->u.text.len == b->u.text.len &&
                   memcmp(a->u.text.bytes, b->u.text.bytes, a->u.text.len) == 0;
        case OBJ_LIST: return seq_equal_ordered(a, b);
        case OBJ_SET:  return seq_equal_unordered(a, b);
        case OBJ_MAP:  return map_equal(a, b);
    }
    return 0;
}

long long suru_equal_int(long long a, long long b) { return a == b; }
long long suru_equal_bool(long long a, long long b) { return (a != 0) == (b != 0); }
long long suru_equal_ref(int kind, const SuruObject *a, const SuruObject *b) {
    (void)kind;
    return object_equal(a, b);
}

/* ------------------------------------------------------------------ */
/*  Text                                                              */
/* ------------------------------------------------------------------ */
static size_t utf8_count_codepoints(const char *bytes, size_t len) {
    size_t n = 0;
    for (size_t i = 0; i < len; i++) {
        if (((unsigned char)bytes[i] & 0xC0) != 0x80) n++;
    }
    return n;
}

static size_t utf8_sequence_length(const unsigned char *s, size_t remaining);

static SuruObject *text_alloc_raw(size_t len) {
    if (len > SIZE_MAX - sizeof(SuruObject) - 1)
        runtime_error(NULL, 0, "allocation size overflow");
    size_t total = sizeof(SuruObject) + len + 1;
    SuruObject *t = (SuruObject *)checked_alloc(1, total);
    memset(t, 0, sizeof(SuruObject));
    t->refs = 1;
    t->obj_kind = OBJ_TEXT;
    t->u.text.bytes = (char *)(t + 1);
    t->u.text.len = len;
#ifdef SURU_RUNTIME_DEBUG
    dbg_register(t);
#endif
    return t;
}

static SuruObject *text_new(const char *bytes, size_t len) {
    SuruObject *t = text_alloc_raw(len);
    if (len) memcpy(t->u.text.bytes, bytes, len);
    t->u.text.bytes[len] = '\0';
    t->u.text.cp_len = utf8_count_codepoints(t->u.text.bytes, len);
    t->u.text.hash = hash_bytes(t->u.text.bytes, len);
    return t;
}

SuruText *suru_text_from_cstr(const char *bytes) {
    if (!bytes) bytes = "";
    return text_new(bytes, strlen(bytes));
}

SuruText *suru_ref_text_join(const SuruText *a, const SuruText *b) {
    if (a && a->obj_kind != OBJ_TEXT)
        runtime_error(NULL, 0, "join on a non-text");
    if (b && b->obj_kind != OBJ_TEXT)
        runtime_error(NULL, 0, "join on a non-text");
    if (!a) return suru_text_from_cstr(b ? b->u.text.bytes : "");
    if (!b) return suru_text_from_cstr(a->u.text.bytes);
    size_t la = a->u.text.len, lb = b->u.text.len;
    char *tmp = (char *)checked_alloc(la + lb + 1, 1);
    memcpy(tmp, a->u.text.bytes, la);
    memcpy(tmp + la, b->u.text.bytes, lb);
    tmp[la + lb] = '\0';
    SuruText *t = text_new(tmp, la + lb);
    checked_free(tmp);
    return t;
}

static SuruText *text_of_ll(long long value) {
    char buf[32];
    int n = snprintf(buf, sizeof(buf), "%lld", value);
    return text_new(buf, (size_t)n);
}

SuruText *suru_ref_text_of_int(long long value) { return text_of_ll(value); }
SuruText *suru_ref_text_of_bool(int value) {
    return suru_text_from_cstr(value ? "true" : "false");
}

long long suru_text_length(const SuruText *t) {
    if (!t) runtime_error(NULL, 0, "length of a null text");
    if (t->obj_kind != OBJ_TEXT) runtime_error(NULL, 0, "length of a non-text");
    return (long long)t->u.text.cp_len;
}

long long suru_text_byte_length(const SuruText *t) {
    if (!t) runtime_error(NULL, 0, "byte length of a null text");
    if (t->obj_kind != OBJ_TEXT) runtime_error(NULL, 0, "byte length of a non-text");
    return (long long)t->u.text.len;
}

SuruText *suru_text_char_at_byte(const SuruText *t, long long offset,
                                 const char *file, long long line) {
    if (!t) runtime_error(file, line, "text iteration over a null text");
    if (t->obj_kind != OBJ_TEXT)
        runtime_error(file, line, "text iteration over a non-text");
    if (offset < 0 || (size_t)offset >= t->u.text.len)
        runtime_error(file, line,
                      "text byte offset %lld out of range for text of %zu bytes",
                      offset, t->u.text.len);
    size_t n = utf8_sequence_length(
        (const unsigned char *)t->u.text.bytes + offset,
        t->u.text.len - (size_t)offset);
    if (n == 0) runtime_error(file, line, "text is not valid UTF-8");
    return text_new(t->u.text.bytes + offset, n);
}

long long suru_text_advance(const SuruText *t, long long offset) {
    if (!t) runtime_error(NULL, 0, "text iteration over a null text");
    if (t->obj_kind != OBJ_TEXT)
        runtime_error(NULL, 0, "text iteration over a non-text");
    if (offset < 0 || (size_t)offset >= t->u.text.len)
        runtime_error(NULL, 0, "text iterator advanced past the end");
    size_t n = utf8_sequence_length(
        (const unsigned char *)t->u.text.bytes + offset,
        t->u.text.len - (size_t)offset);
    if (n == 0) runtime_error(NULL, 0, "text is not valid UTF-8");
    return offset + (long long)n;
}

void suru_global_uninitialized(const char *name, const char *file,
                               long long line) {
    runtime_error(file, line,
                  "global '%s' used before initialization", name ? name : "?");
}

/* Length in bytes of the UTF-8 sequence starting at s, or 0 if malformed. */
static size_t utf8_sequence_length(const unsigned char *s, size_t remaining) {
    if (remaining == 0) return 0;
    unsigned char c = s[0];
    if (c < 0x80) return 1;
    size_t n;
    unsigned int cp;
    if ((c & 0xE0) == 0xC0) { n = 2; cp = c & 0x1F; }
    else if ((c & 0xF0) == 0xE0) { n = 3; cp = c & 0x0F; }
    else if ((c & 0xF8) == 0xF0) { n = 4; cp = c & 0x07; }
    else return 0;
    if (n > remaining) return 0;
    for (size_t i = 1; i < n; i++) {
        if ((s[i] & 0xC0) != 0x80) return 0;
        cp = (cp << 6) | (s[i] & 0x3F);
    }
    if ((n == 2 && cp < 0x80) || (n == 3 && cp < 0x800) ||
        (n == 4 && cp < 0x10000)) return 0;      /* overlong */
    if (cp >= 0xD800 && cp <= 0xDFFF) return 0;  /* surrogate */
    if (cp > 0x10FFFF) return 0;
    return n;
}

static int text_is_valid_utf8(const char *bytes, size_t len) {
    size_t i = 0;
    while (i < len) {
        size_t n = utf8_sequence_length((const unsigned char *)bytes + i, len - i);
        if (n == 0) return 0;
        i += n;
    }
    return 1;
}

/* ------------------------------------------------------------------ */
/*  Process arguments and exit (0.9)                                  */
/* ------------------------------------------------------------------ */
/* argv[0] is the program path and is not a user argument: user argument
 * i (0-based) is argv[i + 1]. The pointers stay valid for the process
 * lifetime, so no copies are made. */
static int saved_argc = 0;
static char **saved_argv = NULL;

void suru_runtime_set_args(int argc, char **argv) {
    saved_argc = argc;
    saved_argv = argv;
}

long long suru_args_count(void) {
    return saved_argc > 1 ? (long long)saved_argc - 1 : 0;
}

SuruText *suru_arg_text(long long index, const char *file, long long line) {
    long long count = suru_args_count();
    if (index < 0 || index >= count)
        runtime_error(file, line,
                      "argument index %lld out of range for %lld argument(s)",
                      index, count);
    const char *bytes = saved_argv[index + 1];
    size_t len = strlen(bytes);
    if (!text_is_valid_utf8(bytes, len))
        runtime_error(file, line, "argument %lld is not valid UTF-8", index);
    return text_new(bytes, len);
}

void suru_fail_with(long long code, const SuruText *message) {
    if (message && message->obj_kind != OBJ_TEXT)
        runtime_error(NULL, 0, "fail_with on a non-text message");
    fflush(stdout);
    if (message) fwrite(message->u.text.bytes, 1, message->u.text.len, stderr);
    fputc('\n', stderr);
    fflush(stderr);
    exit((int)code);
}

long long suru_file_exists(const SuruText *path) {
    if (!path || path->obj_kind != OBJ_TEXT) return 0;
    const char *bytes = path->u.text.bytes;
    if (strlen(bytes) != path->u.text.len) return 0;
    FILE *fp = fopen(bytes, "rb");
    if (!fp) return 0;
    fclose(fp);
    return 1;
}

/* Code point of the first character of t, or -1 when empty. */
long long suru_char_code(const SuruText *t, const char *file, long long line) {
    if (!t) runtime_error(file, line, "char_code on a null text");
    if (t->obj_kind != OBJ_TEXT)
        runtime_error(file, line, "char_code on a non-text");
    if (t->u.text.len == 0) return -1;
    const unsigned char *s = (const unsigned char *)t->u.text.bytes;
    size_t remaining = t->u.text.len;
    unsigned char c = s[0];
    if (c < 0x80) return (long long)c;
    size_t n;
    unsigned int cp;
    if ((c & 0xE0) == 0xC0) { n = 2; cp = c & 0x1F; }
    else if ((c & 0xF0) == 0xE0) { n = 3; cp = c & 0x0F; }
    else if ((c & 0xF8) == 0xF0) { n = 4; cp = c & 0x07; }
    else return -1;
    if (n > remaining) return -1;
    for (size_t i = 1; i < n; i++) {
        if ((s[i] & 0xC0) != 0x80) return -1;
        cp = (cp << 6) | (s[i] & 0x3F);
    }
    if ((n == 2 && cp < 0x80) || (n == 3 && cp < 0x800) ||
        (n == 4 && cp < 0x10000)) return -1;      /* overlong */
    if (cp >= 0xD800 && cp <= 0xDFFF) return -1;  /* surrogate */
    if (cp > 0x10FFFF) return -1;
    return (long long)cp;
}

SuruText *suru_ref_text_at(const SuruText *t, long long index,
                           const char *file, long long line) {
    if (!t) runtime_error(file, line, "at on a null text");
    if (t->obj_kind != OBJ_TEXT) runtime_error(file, line, "at on a non-text");
    if (index < 0) runtime_error(file, line, "text index %lld is negative", index);
    size_t offset = 0, len = t->u.text.len;
    long long cp = 0;
    while (offset < len) {
        size_t n = utf8_sequence_length(
            (const unsigned char *)t->u.text.bytes + offset, len - offset);
        if (n == 0) runtime_error(file, line, "text is not valid UTF-8");
        if (cp == index) return text_new(t->u.text.bytes + offset, n);
        offset += n;
        cp++;
    }
    runtime_error(file, line,
                  "text index %lld out of range for text of length %lld",
                  index, cp);
    return NULL;
}

SuruText *suru_text_gather(const SuruList *list) {
    if (!list || list->obj_kind != OBJ_LIST)
        runtime_error(NULL, 0, "gather on a non-list");
    if (list->u.seq.elem_kind != SURU_KIND_TEXT)
        runtime_error(NULL, 0, "gather requires a List of Text");
    size_t total = 0;
    for (long long i = 0; i < list->u.seq.length; i++) {
        SuruText *part = (SuruText *)list->u.seq.items[i].u.o;
        if (part && part->obj_kind != OBJ_TEXT)
            runtime_error(NULL, 0, "gather requires a List of Text");
        size_t n = part ? part->u.text.len : 0;
        if (n > SIZE_MAX - total) runtime_error(NULL, 0, "gathered text too large");
        total += n;
    }
    SuruObject *r = text_alloc_raw(total);
    size_t at = 0;
    for (long long i = 0; i < list->u.seq.length; i++) {
        SuruText *part = (SuruText *)list->u.seq.items[i].u.o;
        if (!part || part->u.text.len == 0) continue;
        memcpy(r->u.text.bytes + at, part->u.text.bytes, part->u.text.len);
        at += part->u.text.len;
    }
    r->u.text.bytes[total] = '\0';
    r->u.text.len = total;
    r->u.text.cp_len = utf8_count_codepoints(r->u.text.bytes, total);
    r->u.text.hash = hash_bytes(r->u.text.bytes, total);
    return r;
}

SuruText *suru_text_read_file(const SuruText *path,
                              const char *file, long long line) {
    if (!path) runtime_error(file, line, "read_text on a null path");
    if (path->obj_kind != OBJ_TEXT)
        runtime_error(file, line, "read_text on a non-text path");
    const char *p = path->u.text.bytes;
    if (strlen(p) != path->u.text.len)
        runtime_error(file, line, "read_text path contains a NUL byte");
    FILE *fp = fopen(p, "rb");
    if (!fp) runtime_error(file, line, "cannot open text file '%s'", p);
    if (fseek(fp, 0, SEEK_END) != 0) { fclose(fp); runtime_error(file, line,
        "cannot seek text file '%s'", p); }
    long size = ftell(fp);
    if (size < 0) { fclose(fp); runtime_error(file, line,
        "cannot size text file '%s'", p); }
    rewind(fp);
    char *buf = (char *)checked_alloc((size_t)size + 1, 1);
    size_t got = fread(buf, 1, (size_t)size, fp);
    fclose(fp);
    if (got != (size_t)size) { checked_free(buf); runtime_error(file, line,
        "cannot read text file '%s'", p); }
    buf[size] = '\0';
    if (!text_is_valid_utf8(buf, got)) { checked_free(buf); runtime_error(file, line,
        "text file '%s' is not valid UTF-8", p); }
    SuruText *r = text_new(buf, got);
    checked_free(buf);
    return r;
}

static void show_text_literal(const SuruText *t) {
    fputs("text{", stdout);
    if (t) {
        for (size_t i = 0; i < t->u.text.len; i++) {
            char c = t->u.text.bytes[i];
            if (c == '\\' || c == '{' || c == '}') putchar('\\');
            putchar(c);
        }
    }
    putchar('}');
}

void suru_show_text(const SuruText *t) {
    if (!t) { fputs("(null)\n", stdout); return; }
    if (t->obj_kind != OBJ_TEXT) { fputs("(not text)\n", stdout); return; }
    fwrite(t->u.text.bytes, 1, t->u.text.len, stdout);
    putchar('\n');
}

/* ------------------------------------------------------------------ */
/*  Sequences (List/Set storage)                                      */
/* ------------------------------------------------------------------ */
static void seq_grow(SuruObject *o, long long need) {
    if (need <= o->u.seq.cap) return;
    long long cap = o->u.seq.cap ? o->u.seq.cap : 4;
    while (cap < need) {
        if (cap > LLONG_MAX / 2) runtime_error(NULL, 0, "collection too large");
        cap *= 2;
    }
    V *items = (V *)checked_alloc((size_t)cap, sizeof(V));
    if (o->u.seq.length > 0)
        memcpy(items, o->u.seq.items, (size_t)o->u.seq.length * sizeof(V));
    checked_free(o->u.seq.items);
    o->u.seq.items = items;
    o->u.seq.cap = cap;
}

static void seq_check(const SuruObject *o, int obj_kind, int elem_kind,
                      const char *op, const char *file, long long line) {
    if (!o) runtime_error(file, line, "%s on a null collection", op);
    if (o->obj_kind != obj_kind) runtime_error(file, line,
        "%s on the wrong collection kind", op);
    if (o->u.seq.elem_kind != elem_kind) runtime_error(file, line,
        "%s with a mismatched element type", op);
}

static void seq_check_index(const SuruObject *o, long long index,
                            const char *file, long long line, const char *op) {
    if (index < 0 || index >= o->u.seq.length) {
        runtime_error(file, line,
            "%s index %lld out of range for collection of length %lld",
            op, index, o->u.seq.length);
    }
}

/* Build a V from a scalar/object pair according to a kind. */
static V make_v(int kind, long long iv, void *ov) {
    switch (kind) {
        case SURU_KIND_INT:  return v_int(iv);
        case SURU_KIND_BOOL: return v_bool(iv);
        default:             return v_obj(kind, (SuruObject *)ov);
    }
}

/* ------------------------------------------------------------------ */
/*  Lists                                                             */
/* ------------------------------------------------------------------ */
SuruList *suru_list_int(long long count, const long long *values) {
    SuruObject *o = object_new(OBJ_LIST);
    o->u.seq.elem_kind = SURU_KIND_INT;
    seq_grow(o, count);
    for (long long i = 0; i < count; i++) o->u.seq.items[i] = v_int(values[i]);
    o->u.seq.length = count;
    return o;
}

SuruList *suru_list_bool(long long count, const long long *values) {
    SuruObject *o = object_new(OBJ_LIST);
    o->u.seq.elem_kind = SURU_KIND_BOOL;
    seq_grow(o, count);
    for (long long i = 0; i < count; i++) o->u.seq.items[i] = v_bool(values[i]);
    o->u.seq.length = count;
    return o;
}

SuruList *suru_list_text(long long count, SuruText *const *values) {
    SuruObject *o = object_new(OBJ_LIST);
    o->u.seq.elem_kind = SURU_KIND_TEXT;
    seq_grow(o, count);
    for (long long i = 0; i < count; i++) {
        o->u.seq.items[i] = v_obj(SURU_KIND_TEXT, values[i]);
        suru_retain(values[i]);
    }
    o->u.seq.length = count;
    return o;
}

SuruList *suru_list_ref(long long count, SuruObject *const *values) {
    SuruObject *o = object_new(OBJ_LIST);
    int kind = count > 0 ? (int)(values[0] ? ((SuruObject *)values[0])->obj_kind
                                         : OBJ_LIST)
                         : OBJ_LIST;
    (void)kind;
    /* Element kind is carried by the caller's type; runtime derives it from
     * the first ref's object kind, defaulting to LIST for empty. */
    int elem_kind = SURU_KIND_LIST;
    for (long long i = 0; i < count; i++) {
        if (!values[i]) continue;
        SuruObject *c = values[i];
        elem_kind = c->obj_kind == OBJ_MAP ? SURU_KIND_MAP
                  : c->obj_kind == OBJ_SET ? SURU_KIND_SET
                  : c->obj_kind == OBJ_TEXT ? SURU_KIND_TEXT
                  : SURU_KIND_LIST;
        break;
    }
    o->u.seq.elem_kind = elem_kind;
    seq_grow(o, count);
    for (long long i = 0; i < count; i++) {
        o->u.seq.items[i] = v_obj(elem_kind, values[i]);
        suru_retain(values[i]);
    }
    o->u.seq.length = count;
    return o;
}

SuruList *suru_list_ref_kind(int element_kind, long long count,
                             SuruObject *const *values) {
    SuruObject *o = object_new(OBJ_LIST);
    o->u.seq.elem_kind = element_kind;
    seq_grow(o, count);
    for (long long i = 0; i < count; i++) {
        o->u.seq.items[i] = v_obj(element_kind, values[i]);
        suru_retain(values[i]);
    }
    o->u.seq.length = count;
    return o;
}

long long suru_list_length(const SuruList *l) {
    if (!l || l->obj_kind != OBJ_LIST)
        runtime_error(NULL, 0, "length of a non-list");
    return l->u.seq.length;
}

static V seq_at_v(int obj_kind, const SuruObject *l, long long idx, int want_kind,
                  const char *file, long long line, const char *op) {
    seq_check(l, obj_kind, want_kind, op, file, line);
    seq_check_index(l, idx, file, line, op);
    V v = l->u.seq.items[idx];
    v_retain(v);
    return v;
}

static V list_at_v(const SuruList *l, long long idx, int want_kind,
                   const char *file, long long line) {
    return seq_at_v(OBJ_LIST, l, idx, want_kind, file, line, "list index");
}

static V set_at_v(const SuruSet *s, long long idx, int want_kind,
                  const char *file, long long line) {
    return seq_at_v(OBJ_SET, s, idx, want_kind, file, line, "set index");
}

long long suru_list_at_int(const SuruList *l, long long i, const char *f, long long ln) {
    return list_at_v(l, i, SURU_KIND_INT, f, ln).u.i;
}
long long suru_list_at_bool(const SuruList *l, long long i, const char *f, long long ln) {
    return list_at_v(l, i, SURU_KIND_BOOL, f, ln).u.i ? 1 : 0;
}
SuruText *suru_list_at_text(const SuruList *l, long long i, const char *f, long long ln) {
    return (SuruText *)list_at_v(l, i, SURU_KIND_TEXT, f, ln).u.o;
}
SuruObject *suru_list_at_ref(const SuruList *l, long long i, const char *f, long long ln) {
    V v = l->u.seq.items[(seq_check_index(l, i, f, ln, "list index"), i)];
    v_retain(v);
    return v.u.o;
}

static void list_append_v(SuruList *l, int kind, long long iv, void *ov) {
    if (!l || l->obj_kind != OBJ_LIST)
        runtime_error(NULL, 0, "append on a non-list");
    if (l->u.seq.elem_kind != kind)
        runtime_error(NULL, 0, "append with a mismatched element type");
    if (l->refs != 1) runtime_error(NULL, 0, "append on shared storage");
    seq_grow(l, l->u.seq.length + 1);
    V v = make_v(kind, iv, ov);
    l->u.seq.items[l->u.seq.length++] = v;
    v_retain(v);
}

void suru_list_append_int(SuruList *l, long long v) { list_append_v(l, SURU_KIND_INT, v, NULL); }
void suru_list_append_bool(SuruList *l, long long v) { list_append_v(l, SURU_KIND_BOOL, v, NULL); }
void suru_list_append_text(SuruList *l, SuruText *v) { list_append_v(l, SURU_KIND_TEXT, 0, v); }
void suru_list_append_ref(SuruList *l, SuruObject *v) {
    int k = v->obj_kind == OBJ_MAP ? SURU_KIND_MAP
          : v->obj_kind == OBJ_SET ? SURU_KIND_SET
          : v->obj_kind == OBJ_TEXT ? SURU_KIND_TEXT
          : SURU_KIND_LIST;
    list_append_v(l, k, 0, v);
}

static void list_replace_v(SuruList *l, long long idx, int kind, long long iv,
                           void *ov, const char *f, long long ln) {
    seq_check(l, OBJ_LIST, kind, "list replace", f, ln);
    seq_check_index(l, idx, f, ln, "list replace");
    if (l->refs != 1) runtime_error(NULL, 0, "replace on shared storage");
    v_release(l->u.seq.items[idx]);
    l->u.seq.items[idx] = make_v(kind, iv, ov);
    v_retain(l->u.seq.items[idx]);
}

void suru_list_replace_int(SuruList *l, long long i, long long v, const char *f, long long n) {
    list_replace_v(l, i, SURU_KIND_INT, v, NULL, f, n);
}
void suru_list_replace_bool(SuruList *l, long long i, long long v, const char *f, long long n) {
    list_replace_v(l, i, SURU_KIND_BOOL, v, NULL, f, n);
}
void suru_list_replace_text(SuruList *l, long long i, SuruText *v, const char *f, long long n) {
    list_replace_v(l, i, SURU_KIND_TEXT, 0, v, f, n);
}
void suru_list_replace_ref(SuruList *l, long long i, SuruObject *v, const char *f, long long n) {
    int k = v->obj_kind == OBJ_MAP ? SURU_KIND_MAP
          : v->obj_kind == OBJ_SET ? SURU_KIND_SET
          : v->obj_kind == OBJ_TEXT ? SURU_KIND_TEXT
          : SURU_KIND_LIST;
    list_replace_v(l, i, k, 0, v, f, n);
}

void suru_list_remove(SuruList *l, long long idx, const char *f, long long n) {
    if (!l || l->obj_kind != OBJ_LIST)
        runtime_error(f, n, "remove on a non-list");
    seq_check_index(l, idx, f, n, "list remove");
    if (l->refs != 1) runtime_error(f, n, "remove on shared storage");
    v_release(l->u.seq.items[idx]);
    if (idx + 1 < l->u.seq.length) {
        memmove(&l->u.seq.items[idx], &l->u.seq.items[idx + 1],
                (size_t)(l->u.seq.length - idx - 1) * sizeof(V));
    }
    l->u.seq.length--;
}

static V *seq_find(SuruObject *o, V key) {
    for (long long i = 0; i < o->u.seq.length; i++)
        if (v_equal(o->u.seq.items[i], key)) return &o->u.seq.items[i];
    return NULL;
}

/* ------------------------------------------------------------------ */
/*  Sets                                                              */
/* ------------------------------------------------------------------ */
SuruSet *suru_set_empty(SuruValueKind element_kind) {
    if (!kind_is_ref(element_kind) && !kind_is_scalar(element_kind))
        runtime_error(NULL, 0, "invalid set element kind");
    SuruObject *o = object_new(OBJ_SET);
    o->u.seq.elem_kind = (int)element_kind;
    return o;
}

long long suru_set_length(const SuruSet *s) {
    if (!s || s->obj_kind != OBJ_SET) runtime_error(NULL, 0, "length of a non-set");
    return s->u.seq.length;
}

static void set_add_v(SuruSet *s, int kind, long long iv, void *ov) {
    seq_check(s, OBJ_SET, kind, "set add", NULL, 0);
    if (s->refs != 1) runtime_error(NULL, 0, "set add on shared storage");
    V key = make_v(kind, iv, ov);
    if (seq_find(s, key)) return; /* duplicates collapse */
    seq_grow(s, s->u.seq.length + 1);
    s->u.seq.items[s->u.seq.length++] = key;
    v_retain(key);
}

void suru_set_add_int(SuruSet *s, long long v) { set_add_v(s, SURU_KIND_INT, v, NULL); }
void suru_set_add_bool(SuruSet *s, long long v) { set_add_v(s, SURU_KIND_BOOL, v, NULL); }
void suru_set_add_text(SuruSet *s, SuruText *v) { set_add_v(s, SURU_KIND_TEXT, 0, v); }
void suru_set_add_ref(SuruSet *s, SuruObject *v) {
    int k = v->obj_kind == OBJ_MAP ? SURU_KIND_MAP
          : v->obj_kind == OBJ_SET ? SURU_KIND_SET
          : v->obj_kind == OBJ_TEXT ? SURU_KIND_TEXT
          : SURU_KIND_LIST;
    set_add_v(s, k, 0, v);
}

static void set_discard_v(SuruSet *s, int kind, long long iv, void *ov) {
    seq_check(s, OBJ_SET, kind, "set discard", NULL, 0);
    if (s->refs != 1) runtime_error(NULL, 0, "set discard on shared storage");
    V key = make_v(kind, iv, ov);
    V *slot = seq_find(s, key);
    if (!slot) return; /* absent is a no-op */
    long long idx = slot - s->u.seq.items;
    v_release(*slot);
    if (idx + 1 < s->u.seq.length) {
        memmove(&s->u.seq.items[idx], &s->u.seq.items[idx + 1],
                (size_t)(s->u.seq.length - idx - 1) * sizeof(V));
    }
    s->u.seq.length--;
}

void suru_set_discard_int(SuruSet *s, long long v) { set_discard_v(s, SURU_KIND_INT, v, NULL); }
void suru_set_discard_bool(SuruSet *s, long long v) { set_discard_v(s, SURU_KIND_BOOL, v, NULL); }
void suru_set_discard_text(SuruSet *s, SuruText *v) { set_discard_v(s, SURU_KIND_TEXT, 0, v); }
void suru_set_discard_ref(SuruSet *s, SuruObject *v) {
    int k = v->obj_kind == OBJ_MAP ? SURU_KIND_MAP
          : v->obj_kind == OBJ_SET ? SURU_KIND_SET
          : v->obj_kind == OBJ_TEXT ? SURU_KIND_TEXT
          : SURU_KIND_LIST;
    set_discard_v(s, k, 0, v);
}

static long long set_contains_v(const SuruSet *s, int kind, long long iv, void *ov) {
    if (!s || s->obj_kind != OBJ_SET) runtime_error(NULL, 0, "contains on a non-set");
    if (s->u.seq.elem_kind != kind) return 0;
    V key = make_v(kind, iv, ov);
    return seq_find((SuruObject *)s, key) != NULL;
}

long long suru_set_contains_int(const SuruSet *s, long long v) { return set_contains_v(s, SURU_KIND_INT, v, NULL); }
long long suru_set_contains_bool(const SuruSet *s, long long v) { return set_contains_v(s, SURU_KIND_BOOL, v, NULL); }
long long suru_set_contains_text(const SuruSet *s, const SuruText *v) { return set_contains_v(s, SURU_KIND_TEXT, 0, (void *)v); }
long long suru_set_contains_ref(const SuruSet *s, const SuruObject *v) {
    int k = v->obj_kind == OBJ_MAP ? SURU_KIND_MAP
          : v->obj_kind == OBJ_SET ? SURU_KIND_SET
          : v->obj_kind == OBJ_TEXT ? SURU_KIND_TEXT
          : SURU_KIND_LIST;
    return set_contains_v(s, k, 0, (void *)v);
}

/* Set algebra: returns a new set whose storage is built without mutating
 * either operand. op: 0 union, 1 intersection, 2 difference. */
static SuruSet *set_algebra(const SuruSet *a, const SuruSet *b, int op) {
    if (!a || !b || a->obj_kind != OBJ_SET || b->obj_kind != OBJ_SET)
        runtime_error(NULL, 0, "set algebra on a non-set");
    if (a->u.seq.elem_kind != b->u.seq.elem_kind)
        runtime_error(NULL, 0, "set algebra with mismatched element types");
    SuruSet *r = suru_set_empty(a->u.seq.elem_kind);
    for (long long i = 0; i < a->u.seq.length; i++) {
        V item = a->u.seq.items[i];
        int present_in_b = seq_find((SuruObject *)b, item) != NULL;
        int keep = op == 0 /* union */ ? 1
                 : op == 1 /* intersection */ ? present_in_b
                 : /* difference */ !present_in_b;
        if (!keep) continue;
        seq_grow((SuruObject *)r, r->u.seq.length + 1);
        r->u.seq.items[r->u.seq.length++] = item;
        v_retain(item);
    }
    if (op == 0 /* union */) {
        for (long long i = 0; i < b->u.seq.length; i++) {
            V item = b->u.seq.items[i];
            if (seq_find((SuruObject *)r, item)) continue;
            seq_grow((SuruObject *)r, r->u.seq.length + 1);
            r->u.seq.items[r->u.seq.length++] = item;
            v_retain(item);
        }
    }
    return r;
}

SuruSet *suru_ref_set_union(const SuruSet *a, const SuruSet *b) {
    return set_algebra(a, b, 0);
}
SuruSet *suru_ref_set_intersection(const SuruSet *a, const SuruSet *b) {
    return set_algebra(a, b, 1);
}
SuruSet *suru_ref_set_difference(const SuruSet *a, const SuruSet *b) {
    return set_algebra(a, b, 2);
}

long long suru_set_at_int(const SuruSet *s, long long i, const char *f, long long n) {
    return set_at_v(s, i, SURU_KIND_INT, f, n).u.i;
}
long long suru_set_at_bool(const SuruSet *s, long long i, const char *f, long long n) {
    return set_at_v(s, i, SURU_KIND_BOOL, f, n).u.i ? 1 : 0;
}
SuruText *suru_set_at_text(const SuruSet *s, long long i, const char *f, long long n) {
    return (SuruText *)set_at_v(s, i, SURU_KIND_TEXT, f, n).u.o;
}
SuruObject *suru_set_at_ref(const SuruSet *s, long long i, const char *f, long long n) {
    return set_at_v(s, i, SURU_KIND_LIST, f, n).u.o; /* kind checked below */
}

/* ------------------------------------------------------------------ */
/*  Maps                                                              */
/* ------------------------------------------------------------------ */
static void map_rebuild(SuruObject *m) {
    long long need = m->u.map.length + 1;
    long long cap = m->u.map.bucket_cap ? m->u.map.bucket_cap : 16;
    while (cap * 3 / 4 < need) {
        if (cap > LLONG_MAX / 2) runtime_error(NULL, 0, "map too large");
        cap *= 2;
    }
    if (cap != m->u.map.bucket_cap) {
        checked_free(m->u.map.buckets);
        m->u.map.buckets = (long long *)checked_alloc((size_t)cap, sizeof(long long));
        m->u.map.bucket_cap = cap;
    }
    for (long long i = 0; i < m->u.map.bucket_cap; i++) m->u.map.buckets[i] = -1;
    long long mask = m->u.map.bucket_cap - 1;
    for (long long e = 0; e < m->u.map.length; e++) {
        uint64_t h = v_hash(m->u.map.entries[e].key);
        long long idx = (long long)(h & (uint64_t)mask);
        while (m->u.map.buckets[idx] != -1) idx = (idx + 1) & mask;
        m->u.map.buckets[idx] = e;
    }
}

SuruMap *suru_map_empty(SuruValueKind key_kind, SuruValueKind value_kind) {
    SuruObject *m = object_new(OBJ_MAP);
    m->u.map.key_kind = (int)key_kind;
    m->u.map.val_kind = (int)value_kind;
    return m;
}

long long suru_map_length(const SuruMap *m) {
    if (!m || m->obj_kind != OBJ_MAP) runtime_error(NULL, 0, "length of a non-map");
    return m->u.map.length;
}

static void map_reserve(SuruObject *m, long long need) {
    if (need <= m->u.map.cap) return;
    long long cap = m->u.map.cap ? m->u.map.cap : 4;
    while (cap < need) {
        if (cap > LLONG_MAX / 2) runtime_error(NULL, 0, "map too large");
        cap *= 2;
    }
    MapEntry *e = (MapEntry *)checked_alloc((size_t)cap, sizeof(MapEntry));
    if (m->u.map.length > 0)
        memcpy(e, m->u.map.entries, (size_t)m->u.map.length * sizeof(MapEntry));
    checked_free(m->u.map.entries);
    m->u.map.entries = e;
    m->u.map.cap = cap;
}

static long long map_find_v(const SuruObject *m, V key) {
    if (m->u.map.bucket_cap == 0) return -1;
    uint64_t h = v_hash(key);
    long long mask = m->u.map.bucket_cap - 1;
    long long idx = (long long)(h & (uint64_t)mask);
    for (long long p = 0; p < m->u.map.bucket_cap; p++) {
        long long slot = m->u.map.buckets[idx];
        if (slot == -1) return -1;
        if (slot >= 0 && v_equal(m->u.map.entries[slot].key, key)) return slot;
        idx = (idx + 1) & mask;
    }
    return -1;
}

static V map_key_v(const SuruObject *m, long long ki, const char *ks) {
    return make_v(m->u.map.key_kind, ki, (void *)ks);
}
static V map_val_v(const SuruObject *m, long long vi, const char *vs) {
    return make_v(m->u.map.val_kind, vi, (void *)vs);
}

long long suru_map_contains(SuruMap *m, long long ki, const char *ks) {
    if (!m || m->obj_kind != OBJ_MAP) runtime_error(NULL, 0, "contains on a non-map");
    return map_find_v(m, map_key_v(m, ki, ks)) >= 0;
}

void suru_map_get(SuruMap *m, long long ki, const char *ks,
                  long long *out_i, void **out_s,
                  const char *f, long long ln) {
    if (!m || m->obj_kind != OBJ_MAP) runtime_error(f, ln, "get on a non-map");
    long long slot = map_find_v(m, map_key_v(m, ki, ks));
    if (slot < 0) runtime_error(f, ln, "get of a missing map key");
    V v = m->u.map.entries[slot].val;
    if (kind_is_ref(v.kind)) {
        if (out_s) { suru_retain(v.u.o); *out_s = v.u.o; }
    } else if (out_i) {
        *out_i = v.u.i;
    }
}

static void map_buckets_ensure(SuruObject *m, long long need) {
    long long old_cap = m->u.map.bucket_cap;
    long long cap = old_cap ? old_cap : 16;
    if (old_cap == 0) {
        /* fall through to allocate the initial table */
    } else if (cap * 3 / 4 >= need) {
        return;
    }
    while (cap * 3 / 4 < need) cap *= 2;
    checked_free(m->u.map.buckets);
    m->u.map.buckets = (long long *)checked_alloc((size_t)cap, sizeof(long long));
    m->u.map.bucket_cap = cap;
    for (long long i = 0; i < cap; i++) m->u.map.buckets[i] = -1;
    long long mask = cap - 1;
    for (long long e = 0; e < m->u.map.length; e++) {
        uint64_t h = v_hash(m->u.map.entries[e].key);
        long long idx = (long long)(h & (uint64_t)mask);
        while (m->u.map.buckets[idx] != -1) idx = (idx + 1) & mask;
        m->u.map.buckets[idx] = e;
    }
}

static void map_insert_v(SuruObject *m, V key, V val, const char *f, long long ln) {
    if (!m || m->obj_kind != OBJ_MAP) runtime_error(f, ln, "insert on a non-map");
    if (m->refs != 1) runtime_error(f, ln, "insert on shared storage");
    if (map_find_v(m, key) >= 0) runtime_error(f, ln, "insert of a duplicate map key");
    map_reserve(m, m->u.map.length + 1);
    map_buckets_ensure(m, m->u.map.length + 1);
    long long slot = m->u.map.length;
    MapEntry *e = &m->u.map.entries[slot];
    e->key = key;
    e->val = val;
    v_retain(key);
    v_retain(val);
    long long mask = m->u.map.bucket_cap - 1;
    uint64_t h = v_hash(key);
    long long idx = (long long)(h & (uint64_t)mask);
    while (m->u.map.buckets[idx] != -1) idx = (idx + 1) & mask;
    m->u.map.buckets[idx] = slot;
    m->u.map.length++;
}

void suru_map_insert(SuruMap *m, long long ki, const char *ks,
                     long long vi, const char *vs, const char *f, long long ln) {
    map_insert_v(m, map_key_v(m, ki, ks), map_val_v(m, vi, vs), f, ln);
}

void suru_map_replace(SuruMap *m, long long ki, const char *ks,
                      long long vi, const char *vs, const char *f, long long ln) {
    if (!m || m->obj_kind != OBJ_MAP) runtime_error(f, ln, "replace on a non-map");
    if (m->refs != 1) runtime_error(f, ln, "replace on shared storage");
    long long slot = map_find_v(m, map_key_v(m, ki, ks));
    if (slot < 0) runtime_error(f, ln, "replace of a missing map key");
    v_release(m->u.map.entries[slot].val);
    m->u.map.entries[slot].val = map_val_v(m, vi, vs);
    v_retain(m->u.map.entries[slot].val);
}

void suru_map_remove(SuruMap *m, long long ki, const char *ks,
                     const char *f, long long ln) {
    if (!m || m->obj_kind != OBJ_MAP) runtime_error(f, ln, "remove on a non-map");
    if (m->refs != 1) runtime_error(f, ln, "remove on shared storage");
    long long slot = map_find_v(m, map_key_v(m, ki, ks));
    if (slot < 0) runtime_error(f, ln, "remove of a missing map key");
    v_release(m->u.map.entries[slot].key);
    v_release(m->u.map.entries[slot].val);
    if (slot + 1 < m->u.map.length) {
        memmove(&m->u.map.entries[slot], &m->u.map.entries[slot + 1],
                (size_t)(m->u.map.length - slot - 1) * sizeof(MapEntry));
    }
    m->u.map.length--;
    map_rebuild(m);
}

/* Total order for sorted views: Int numeric, Bool false<true, Text by UTF-8
 * code point (= byte lexicographic for valid UTF-8). Other kinds are not
 * orderable and are rejected by the compiler; defend here anyway. */
static int v_order(V a, V b) {
    if (a.kind != b.kind) runtime_error(NULL, 0, "sorted view of mixed kinds");
    switch (a.kind) {
        case SURU_KIND_INT:  return (a.u.i > b.u.i) - (a.u.i < b.u.i);
        case SURU_KIND_BOOL: return (a.u.i > b.u.i) - (a.u.i < b.u.i);
        case SURU_KIND_TEXT: {
            const SuruText *x = (const SuruText *)a.u.o;
            const SuruText *y = (const SuruText *)b.u.o;
            size_t n = x->u.text.len < y->u.text.len ? x->u.text.len : y->u.text.len;
            int c = n ? memcmp(x->u.text.bytes, y->u.text.bytes, n) : 0;
            if (c) return c;
            return (x->u.text.len > y->u.text.len) - (x->u.text.len < y->u.text.len);
        }
        default:
            runtime_error(NULL, 0, "sorted view requires Int, Bool, or Text");
    }
    return 0;
}

static int v_order_qsort(const void *pa, const void *pb) {
    return v_order(*(const V *)pa, *(const V *)pb);
}

static SuruList *sorted_list_of(const V *items, long long n, int elem_kind) {
    SuruObject *l = object_new(OBJ_LIST);
    l->u.seq.elem_kind = elem_kind;
    seq_grow(l, n);
    for (long long i = 0; i < n; i++) {
        l->u.seq.items[i] = items[i];
        v_retain(items[i]);
    }
    l->u.seq.length = n;
    if (n > 1) qsort(l->u.seq.items, (size_t)n, sizeof(V), v_order_qsort);
    return l;
}

SuruList *suru_ref_set_sorted(const SuruSet *set) {
    if (!set || set->obj_kind != OBJ_SET) runtime_error(NULL, 0, "sorted on a non-set");
    return sorted_list_of(set->u.seq.items, set->u.seq.length, set->u.seq.elem_kind);
}

SuruList *suru_map_sorted_keys(const SuruMap *map) {
    if (!map || map->obj_kind != OBJ_MAP) runtime_error(NULL, 0, "sorted_keys on a non-map");
    SuruObject *l = object_new(OBJ_LIST);
    l->u.seq.elem_kind = map->u.map.key_kind;
    seq_grow(l, map->u.map.length);
    for (long long i = 0; i < map->u.map.length; i++) {
        l->u.seq.items[i] = map->u.map.entries[i].key;
        v_retain(l->u.seq.items[i]);
    }
    l->u.seq.length = map->u.map.length;
    if (l->u.seq.length > 1)
        qsort(l->u.seq.items, (size_t)l->u.seq.length, sizeof(V), v_order_qsort);
    return l;
}

void suru_map_key_at(SuruMap *m, long long index, long long *out_i, void **out_s,
                     const char *f, long long ln) {
    if (!m || m->obj_kind != OBJ_MAP) runtime_error(f, ln, "iteration on a non-map");
    if (index < 0 || index >= m->u.map.length)
        runtime_error(f, ln, "map key index %lld out of range", index);
    V k = m->u.map.entries[index].key;
    if (kind_is_ref(k.kind)) {
        if (out_s) { suru_retain(k.u.o); *out_s = k.u.o; }
    } else if (out_i) {
        *out_i = k.u.i;
    }
}

/* ------------------------------------------------------------------ */
/*  Display                                                           */
/* ------------------------------------------------------------------ */
static void show_value_inline(V v);

static void show_list_inline(const SuruObject *l) {
    fputs("list{", stdout);
    for (long long i = 0; i < l->u.seq.length; i++) {
        if (i) fputs(", ", stdout);
        show_value_inline(l->u.seq.items[i]);
    }
    fputc('}', stdout);
}

static void show_set_inline(const SuruObject *s) {
    fputs("set{", stdout);
    for (long long i = 0; i < s->u.seq.length; i++) {
        if (i) fputs(", ", stdout);
        show_value_inline(s->u.seq.items[i]);
    }
    fputc('}', stdout);
}

static void show_map_inline(const SuruObject *m) {
    fputs("map{", stdout);
    for (long long i = 0; i < m->u.map.length; i++) {
        if (i) fputs(", ", stdout);
        show_value_inline(m->u.map.entries[i].key);
        fputs(" to ", stdout);
        show_value_inline(m->u.map.entries[i].val);
    }
    fputc('}', stdout);
}

static void show_value_inline(V v) {
    switch (v.kind) {
        case SURU_KIND_INT:  printf("%lld", v.u.i); break;
        case SURU_KIND_BOOL: fputs(v.u.i ? "true" : "false", stdout); break;
        case SURU_KIND_TEXT: show_text_literal(v.u.o); break;
        case SURU_KIND_LIST: show_list_inline(v.u.o); break;
        case SURU_KIND_SET:  show_set_inline(v.u.o); break;
        case SURU_KIND_MAP:  show_map_inline(v.u.o); break;
    }
}

void suru_show_int(long long v) { printf("%lld\n", v); }
void suru_show_bool(int v) { fputs(v ? "true\n" : "false\n", stdout); }

void suru_show_list(const SuruList *l) {
    if (!l || l->obj_kind != OBJ_LIST) { fputs("(not a list)\n", stdout); return; }
    show_list_inline(l);
    fputc('\n', stdout);
}

void suru_show_set(const SuruSet *s) {
    if (!s || s->obj_kind != OBJ_SET) { fputs("(not a set)\n", stdout); return; }
    show_set_inline(s);
    fputc('\n', stdout);
}

void suru_show_map(const SuruMap *m) {
    if (!m || m->obj_kind != OBJ_MAP) { fputs("(not a map)\n", stdout); return; }
    show_map_inline(m);
    fputc('\n', stdout);
}

/* ------------------------------------------------------------------ */
/*  Copy-on-write clone                                               */
/* ------------------------------------------------------------------ */
static SuruObject *list_clone(const SuruObject *src);

static SuruObject *object_clone(const SuruObject *src) {
    switch (src->obj_kind) {
        case OBJ_LIST:
            return (SuruObject *)list_clone(src);
        case OBJ_SET: {
            SuruObject *s = object_new(OBJ_SET);
            s->u.seq.elem_kind = src->u.seq.elem_kind;
            seq_grow(s, src->u.seq.length);
            for (long long i = 0; i < src->u.seq.length; i++) {
                s->u.seq.items[i] = src->u.seq.items[i];
                v_retain(s->u.seq.items[i]);
            }
            s->u.seq.length = src->u.seq.length;
            return s;
        }
        case OBJ_MAP: {
            SuruObject *m = object_new(OBJ_MAP);
            m->u.map.key_kind = src->u.map.key_kind;
            m->u.map.val_kind = src->u.map.val_kind;
            map_reserve(m, src->u.map.length);
            for (long long i = 0; i < src->u.map.length; i++) {
                m->u.map.entries[i] = src->u.map.entries[i];
                v_retain(m->u.map.entries[i].key);
                v_retain(m->u.map.entries[i].val);
            }
            m->u.map.length = src->u.map.length;
            map_rebuild(m);
            return m;
        }
        case OBJ_TEXT:
            return text_new(src->u.text.bytes, src->u.text.len);
    }
    return NULL;
}

static SuruObject *list_clone(const SuruObject *src) {
    SuruObject *l = object_new(OBJ_LIST);
    l->u.seq.elem_kind = src->u.seq.elem_kind;
    seq_grow(l, src->u.seq.length);
    for (long long i = 0; i < src->u.seq.length; i++) {
        l->u.seq.items[i] = src->u.seq.items[i];
        v_retain(l->u.seq.items[i]);
    }
    l->u.seq.length = src->u.seq.length;
    return l;
}

SuruObject *suru_prepare_mutation(SuruObject **slot) {
    if (!slot || !*slot) runtime_error(NULL, 0, "mutation of a null collection");
    SuruObject *old = *slot;
    if (old->obj_kind != OBJ_LIST && old->obj_kind != OBJ_MAP &&
        old->obj_kind != OBJ_SET)
        runtime_error(NULL, 0, "mutation requires a collection");
    if (old->refs == 1) return old;
    SuruObject *clone = object_clone(old);
    *slot = clone;
    suru_release(old);
    return clone;
}
