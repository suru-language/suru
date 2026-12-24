/*
 * runtime_bridge.c - SURU runtime public ABI bridge (0.13).
 *
 * Preserves the public suru_* symbols and signatures from suru_runtime.h.
 *
 * C-only build (default): every entry point calls the C reference.
 * Mixed build (SURU_RUNTIME_USE_SURU): migrated entry points validate and
 * retain borrowed reference operands, then call the SURU implementations
 * (suru_rt_*) emitted by the SURU-written LLVM backend. SURU functions
 * auto-release reference parameters at exit, so the wrapper's retain balances
 * the callee's release and the returned value is an owned reference for the
 * caller. Invalid or unsupported inputs fall back to the C reference so error
 * messages and edge behavior stay identical.
 */
#include "suru_runtime.h"
#include "runtime_internal.h"

#ifdef SURU_RUNTIME_USE_SURU
/* SURU-written runtime implementations (runtime/suru, .suru units). */
SuruText *suru_rt_text_of_int(long long value);
SuruText *suru_rt_text_of_bool(long long value);
SuruText *suru_rt_text_join(const SuruText *a, const SuruText *b);
SuruText *suru_rt_text_at(const SuruText *t, long long index);
SuruSet *suru_rt_set_union_int(const SuruSet *a, const SuruSet *b);
SuruSet *suru_rt_set_union_bool(const SuruSet *a, const SuruSet *b);
SuruSet *suru_rt_set_union_text(const SuruSet *a, const SuruSet *b);
SuruSet *suru_rt_set_intersection_int(const SuruSet *a, const SuruSet *b);
SuruSet *suru_rt_set_intersection_bool(const SuruSet *a, const SuruSet *b);
SuruSet *suru_rt_set_intersection_text(const SuruSet *a, const SuruSet *b);
SuruSet *suru_rt_set_difference_int(const SuruSet *a, const SuruSet *b);
SuruSet *suru_rt_set_difference_bool(const SuruSet *a, const SuruSet *b);
SuruSet *suru_rt_set_difference_text(const SuruSet *a, const SuruSet *b);
SuruList *suru_rt_set_sorted_int(const SuruSet *set);
SuruList *suru_rt_set_sorted_bool(const SuruSet *set);
#endif

SuruText *suru_text_of_int(long long value) {
#ifdef SURU_RUNTIME_USE_SURU
    return suru_rt_text_of_int(value);
#else
    return suru_ref_text_of_int(value);
#endif
}

SuruText *suru_text_of_bool(int value) {
#ifdef SURU_RUNTIME_USE_SURU
    return suru_rt_text_of_bool(value ? 1 : 0);
#else
    return suru_ref_text_of_bool(value);
#endif
}

SuruText *suru_text_join(const SuruText *a, const SuruText *b) {
#ifdef SURU_RUNTIME_USE_SURU
    if (!a || !b) return suru_ref_text_join(a, b);
    suru_retain((SuruObject *)a);
    suru_retain((SuruObject *)b);
    return suru_rt_text_join(a, b);
#else
    return suru_ref_text_join(a, b);
#endif
}

#ifdef SURU_RUNTIME_USE_SURU
/* Mirror the C reference's UTF-8 sequence validator so the bridge can decide
 * whether the SURU code-point walk is valid. Invalid UTF-8 (even after the
 * target index is not inspected) must fall back to preserve diagnostics. */
static size_t bridge_utf8_sequence_length(const unsigned char *s,
                                          size_t remaining) {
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
        (n == 4 && cp < 0x10000)) return 0;
    if (cp >= 0xD800 && cp <= 0xDFFF) return 0;
    if (cp > 0x10FFFF) return 0;
    return n;
}

/* A text_at call may take the SURU path only when the reference semantics
 * would succeed: non-null Text, non-negative index, valid UTF-8 up to and
 * including the target code point, and the target within range. Null,
 * non-Text, negative, malformed UTF-8, and out-of-range cases call the C
 * reference with the original file/line to preserve exact diagnostics. */
static int bridge_text_at_valid(const SuruText *t, long long index) {
    if (!t || t->obj_kind != OBJ_TEXT || index < 0) return 0;
    size_t offset = 0;
    size_t len = t->u.text.len;
    long long cp = 0;
    while (offset < len) {
        size_t n = bridge_utf8_sequence_length(
            (const unsigned char *)t->u.text.bytes + offset, len - offset);
        if (n == 0) return 0;
        if (cp == index) return 1;
        offset += n;
        cp++;
    }
    return 0;
}
#endif

SuruText *suru_text_at(const SuruText *t, long long index,
                       const char *file, long long line) {
#ifdef SURU_RUNTIME_USE_SURU
    if (bridge_text_at_valid(t, index)) {
        suru_retain((SuruObject *)t);
        return suru_rt_text_at(t, index);
    }
#endif
    return suru_ref_text_at(t, index, file, line);
}

SuruList *suru_set_sorted(const SuruSet *set) {
#ifdef SURU_RUNTIME_USE_SURU
    if (set && set->obj_kind == OBJ_SET &&
        (set->u.seq.elem_kind == SURU_KIND_INT ||
         set->u.seq.elem_kind == SURU_KIND_BOOL)) {
        suru_retain((SuruObject *)set);
        if (set->u.seq.elem_kind == SURU_KIND_INT)
            return suru_rt_set_sorted_int(set);
        return suru_rt_set_sorted_bool(set);
    }
#endif
    return suru_ref_set_sorted(set);
}

#ifdef SURU_RUNTIME_USE_SURU
typedef SuruSet *(*SetBinaryFn)(const SuruSet *, const SuruSet *);

static SuruSet *set_algebra_dispatch(const SuruSet *a, const SuruSet *b,
                                     int op) {
    int ka = -1, kb = -1;
    if (a && a->obj_kind == OBJ_SET) ka = a->u.seq.elem_kind;
    if (b && b->obj_kind == OBJ_SET) kb = b->u.seq.elem_kind;
    if (ka >= 0 && kb >= 0 && ka == kb) {
        SetBinaryFn fn = NULL;
        switch (ka) {
            case SURU_KIND_INT:
                fn = op == 0 ? suru_rt_set_union_int
                   : op == 1 ? suru_rt_set_intersection_int
                             : suru_rt_set_difference_int;
                break;
            case SURU_KIND_BOOL:
                fn = op == 0 ? suru_rt_set_union_bool
                   : op == 1 ? suru_rt_set_intersection_bool
                             : suru_rt_set_difference_bool;
                break;
            case SURU_KIND_TEXT:
                fn = op == 0 ? suru_rt_set_union_text
                   : op == 1 ? suru_rt_set_intersection_text
                             : suru_rt_set_difference_text;
                break;
        }
        if (fn) {
            suru_retain((SuruObject *)a);
            suru_retain((SuruObject *)b);
            return fn(a, b);
        }
    }
    return op == 0 ? suru_ref_set_union(a, b)
         : op == 1 ? suru_ref_set_intersection(a, b)
                   : suru_ref_set_difference(a, b);
}
#endif

SuruSet *suru_set_union(const SuruSet *a, const SuruSet *b) {
#ifdef SURU_RUNTIME_USE_SURU
    return set_algebra_dispatch(a, b, 0);
#else
    return suru_ref_set_union(a, b);
#endif
}

SuruSet *suru_set_intersection(const SuruSet *a, const SuruSet *b) {
#ifdef SURU_RUNTIME_USE_SURU
    return set_algebra_dispatch(a, b, 1);
#else
    return suru_ref_set_intersection(a, b);
#endif
}

SuruSet *suru_set_difference(const SuruSet *a, const SuruSet *b) {
#ifdef SURU_RUNTIME_USE_SURU
    return set_algebra_dispatch(a, b, 2);
#else
    return suru_ref_set_difference(a, b);
#endif
}
