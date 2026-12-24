/*
 * runtime_internal.h - SURU runtime internal object layout (0.13).
 *
 * Shared by the C reference implementation (suru_runtime.c) and the public
 * ABI bridge (runtime_bridge.c). Not part of the public runtime interface.
 */
#ifndef SURU_RUNTIME_INTERNAL_H
#define SURU_RUNTIME_INTERNAL_H

#include "suru_runtime.h"

#include <stddef.h>
#include <stdint.h>

enum { OBJ_LIST = 1, OBJ_MAP = 2, OBJ_SET = 3, OBJ_TEXT = 4 };

typedef struct {
    int kind;
    union {
        long long i;
        SuruObject *o;
    } u;
} V;

typedef struct {
    V key;
    V val;
} MapEntry;

struct SuruObject {
    size_t refs;
    int obj_kind;
    union {
        struct {
            int elem_kind;
            long long length;
            long long cap;
            V *items;
        } seq;
        struct {
            int key_kind;
            int val_kind;
            long long length;
            long long cap;
            MapEntry *entries;
            long long bucket_cap;
            long long *buckets;
        } map;
        struct {
            char *bytes;
            size_t len;
            size_t cp_len;
            uint64_t hash;
        } text;
    } u;
};

/* C reference implementations of the migrated public entry points. */
SuruText *suru_ref_text_join(const SuruText *a, const SuruText *b);
SuruText *suru_ref_text_of_int(long long value);
SuruText *suru_ref_text_of_bool(int value);
SuruText *suru_ref_text_at(const SuruText *t, long long index,
                           const char *file, long long line);
SuruSet *suru_ref_set_union(const SuruSet *a, const SuruSet *b);
SuruSet *suru_ref_set_intersection(const SuruSet *a, const SuruSet *b);
SuruSet *suru_ref_set_difference(const SuruSet *a, const SuruSet *b);
SuruList *suru_ref_set_sorted(const SuruSet *set);

#endif /* SURU_RUNTIME_INTERNAL_H */
