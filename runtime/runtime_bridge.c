/*
 * runtime_bridge.c - SURU runtime public ABI bridge (0.12).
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
SuruSet *suru_rt_set_union_int(const SuruSet *a, const SuruSet *b);
SuruSet *suru_rt_set_union_bool(const SuruSet *a, const SuruSet *b);
SuruSet *suru_rt_set_union_text(const SuruSet *a, const SuruSet *b);
SuruSet *suru_rt_set_intersection_int(const SuruSet *a, const SuruSet *b);
SuruSet *suru_rt_set_intersection_bool(const SuruSet *a, const SuruSet *b);
SuruSet *suru_rt_set_intersection_text(const SuruSet *a, const SuruSet *b);
SuruSet *suru_rt_set_difference_int(const SuruSet *a, const SuruSet *b);
SuruSet *suru_rt_set_difference_bool(const SuruSet *a, const SuruSet *b);
SuruSet *suru_rt_set_difference_text(const SuruSet *a, const SuruSet *b);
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
