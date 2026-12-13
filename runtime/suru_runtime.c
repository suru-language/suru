/*
 * suru_runtime.c - SURU runtime (0.4).
 *
 * Reference-counted collections with copy-on-write value semantics.
 * Linked into every compiled SURU program; kept separate from the compiler
 * and the LLVM backend.
 *
 * Memory contract: docs/decisions/2026-12-12_memory-management.md
 */
#include "suru_runtime.h"

#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>
#include <stdint.h>

typedef enum {
    SURU_OBJECT_LIST = 1,
    SURU_OBJECT_MAP = 2
} SuruObjectKind;

typedef struct {
    long long key_i;
    const char *key_s;
    long long val_i;
    const char *val_s;
} SuruMapEntry;

struct SuruObject {
    size_t refs;
    SuruObjectKind object_kind;
    union {
        struct {
            SuruValueKind kind;
            long long length;
            long long capacity;
            void *elements;
        } list;
        struct {
            SuruValueKind key_kind;
            SuruValueKind value_kind;
            long long length;
            long long capacity;
            SuruMapEntry *entries;
            long long bucket_capacity;
            long long *buckets;
        } map;
    } u;
};

/* ------------------------------------------------------------------ */
/*  Allocation bookkeeping                                              */
/* ------------------------------------------------------------------ */
static long long live_allocations = 0;
static long long alloc_counter = 0;
static long long alloc_fail_after = -1;
static int runtime_initialized = 0;

void suru_test_alloc_fail_after(long long n) {
    alloc_fail_after = n;
    alloc_counter = 0;
}

static void runtime_error(const char *file, long long line,
                          const char *fmt, ...) {
    va_list args;
    fflush(stdout);
    if (file && file[0]) {
        fprintf(stderr, "%s:%lld: runtime error: ", file, line);
    } else {
        fputs("suru runtime error: ", stderr);
    }
    va_start(args, fmt);
    vfprintf(stderr, fmt, args);
    va_end(args);
    fputc('\n', stderr);
    exit(1);
}

static void *checked_alloc(size_t count, size_t elem_size) {
    if (alloc_fail_after >= 0 && alloc_counter >= alloc_fail_after) {
        runtime_error(NULL, 0, "simulated allocation failure");
    }
    alloc_counter++;

    if (elem_size != 0 && count > SIZE_MAX / elem_size) {
        runtime_error(NULL, 0, "allocation size overflow");
    }
    size_t total = count * elem_size;
    if (total == 0) total = 1;
    void *p = malloc(total);
    if (!p) runtime_error(NULL, 0, "out of memory");
    live_allocations++;
    return p;
}

static void checked_free(void *p) {
    if (!p) return;
    live_allocations--;
    free(p);
}

void suru_runtime_init(void) {
    runtime_initialized = 1;
}

void suru_runtime_shutdown(void) {
    if (!runtime_initialized) return;
    if (live_allocations != 0) {
        fprintf(stderr,
                "suru runtime: %lld allocation(s) still live at shutdown\n",
                live_allocations);
        if (getenv("SURU_RUNTIME_LEAK_CHECK")) {
            fflush(stderr);
            exit(1);
        }
    }
    runtime_initialized = 0;
}

long long suru_runtime_live_allocations(void) {
    return live_allocations;
}

/* ------------------------------------------------------------------ */
/*  Objects                                                             */
/* ------------------------------------------------------------------ */
static SuruObject *object_new(SuruObjectKind kind) {
    SuruObject *o = (SuruObject *)checked_alloc(1, sizeof(SuruObject));
    o->refs = 1;
    o->object_kind = kind;
    return o;
}

static void object_destroy(SuruObject *o) {
    if (o->object_kind == SURU_OBJECT_LIST) {
        checked_free(o->u.list.elements);
    } else if (o->object_kind == SURU_OBJECT_MAP) {
        checked_free(o->u.map.entries);
        checked_free(o->u.map.buckets);
    }
    checked_free(o);
}

void suru_retain(SuruObject *object) {
    if (!object) return;
    if (object->refs == 0) {
        runtime_error(NULL, 0, "retain of a dead collection");
    }
    object->refs++;
}

void suru_release(SuruObject *object) {
    if (!object) return;
    if (object->refs == 0) {
        runtime_error(NULL, 0, "release of a dead collection (double release)");
    }
    object->refs--;
    if (object->refs == 0) object_destroy(object);
}

static void require_object(const SuruObject *o, SuruObjectKind kind,
                           const char *op, const char *file, long long line) {
    if (!o) runtime_error(file, line, "%s on a null collection", op);
    if (o->object_kind != kind) {
        runtime_error(file, line, "%s on the wrong collection kind", op);
    }
}

static void require_unique(const SuruObject *o, const char *op) {
    if (o->refs != 1) {
        runtime_error(NULL, 0, "%s on shared collection storage", op);
    }
}

/* ------------------------------------------------------------------ */
/*  Scalar helpers                                                      */
/* ------------------------------------------------------------------ */
static size_t scalar_size(SuruValueKind kind) {
    return kind == SURU_KIND_TEXT ? sizeof(char *) : sizeof(long long);
}

static long long normalize_i64(SuruValueKind kind, long long v) {
    return kind == SURU_KIND_BOOL ? (v ? 1 : 0) : v;
}

static uint64_t hash_text(const char *s) {
    uint64_t h = 1469598103934665603ULL; /* FNV-1a 64 offset basis */
    if (s) {
        for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
            h ^= (uint64_t)(*p);
            h *= 1099511628211ULL;
        }
    }
    return h;
}

static uint64_t hash_i64(long long v) {
    return (uint64_t)v;
}

/* ------------------------------------------------------------------ */
/*  Output                                                              */
/* ------------------------------------------------------------------ */
void suru_show_int(long long value) {
    printf("%lld\n", value);
}

void suru_show_text(const char *value) {
    if (!value) {
        fputs("(null)\n", stdout);
        return;
    }
    fputs(value, stdout);
    putchar('\n');
}

void suru_show_bool(int value) {
    fputs(value ? "true\n" : "false\n", stdout);
}

static void show_text_literal(const char *s) {
    fputs("text{", stdout);
    if (s) {
        for (const char *p = s; *p; p++) {
            if (*p == '\\' || *p == '{' || *p == '}') putchar('\\');
            putchar(*p);
        }
    }
    putchar('}');
}

static void show_scalar(SuruValueKind kind, long long iv, const char *sv) {
    switch (kind) {
        case SURU_KIND_INT:
            printf("%lld", iv);
            break;
        case SURU_KIND_BOOL:
            fputs(iv ? "true" : "false", stdout);
            break;
        case SURU_KIND_TEXT:
            show_text_literal(sv);
            break;
    }
}

void suru_show_list(const SuruList *list) {
    if (!list) { fputs("(null list)\n", stdout); return; }
    if (list->object_kind != SURU_OBJECT_LIST) {
        fputs("(not a list)\n", stdout);
        return;
    }
    fputs("list{", stdout);
    for (long long i = 0; i < list->u.list.length; i++) {
        if (i > 0) fputs(", ", stdout);
        switch (list->u.list.kind) {
            case SURU_KIND_INT:
                printf("%lld", ((const long long *)list->u.list.elements)[i]);
                break;
            case SURU_KIND_BOOL:
                fputs(((const long long *)list->u.list.elements)[i]
                          ? "true" : "false", stdout);
                break;
            case SURU_KIND_TEXT:
                show_text_literal(((const char *const *)list->u.list.elements)[i]);
                break;
        }
    }
    fputs("}\n", stdout);
}

void suru_show_map(const SuruMap *map) {
    if (!map) { fputs("(null map)\n", stdout); return; }
    if (map->object_kind != SURU_OBJECT_MAP) {
        fputs("(not a map)\n", stdout);
        return;
    }
    fputs("map{", stdout);
    for (long long i = 0; i < map->u.map.length; i++) {
        if (i > 0) fputs(", ", stdout);
        const SuruMapEntry *e = &map->u.map.entries[i];
        show_scalar(map->u.map.key_kind, e->key_i, e->key_s);
        fputs(" to ", stdout);
        show_scalar(map->u.map.value_kind, e->val_i, e->val_s);
    }
    fputs("}\n", stdout);
}

/* ------------------------------------------------------------------ */
/*  Lists                                                               */
/* ------------------------------------------------------------------ */
static SuruList *list_new(SuruValueKind kind, long long count,
                          const void *values) {
    if (count < 0) runtime_error(NULL, 0, "negative list length");
    if (count > 0 && !values) runtime_error(NULL, 0, "null list elements");

    SuruObject *o = object_new(SURU_OBJECT_LIST);
    o->u.list.kind = kind;
    o->u.list.length = count;
    o->u.list.capacity = count;
    o->u.list.elements = NULL;
    if (count > 0) {
        size_t es = scalar_size(kind);
        o->u.list.elements = checked_alloc((size_t)count, es);
        memcpy(o->u.list.elements, values, (size_t)count * es);
    }
    return o;
}

SuruList *suru_list_int(long long count, const long long *values) {
    return list_new(SURU_KIND_INT, count, values);
}

SuruList *suru_list_text(long long count, const char *const *values) {
    return list_new(SURU_KIND_TEXT, count, values);
}

SuruList *suru_list_bool(long long count, const long long *values) {
    return list_new(SURU_KIND_BOOL, count, values);
}

long long suru_list_length(const SuruList *list) {
    require_object(list, SURU_OBJECT_LIST, "length", NULL, 0);
    return list->u.list.length;
}

static void check_list_index(const SuruList *list, long long index,
                             const char *file, long long line,
                             const char *op) {
    require_object(list, SURU_OBJECT_LIST, op, file, line);
    if (index < 0 || index >= list->u.list.length) {
        runtime_error(file, line,
                      "%s index %lld out of range for list of length %lld",
                      op, index, list->u.list.length);
    }
}

static void check_list_access(const SuruList *list, SuruValueKind kind,
                              long long index, const char *file, long long line,
                              const char *op) {
    require_object(list, SURU_OBJECT_LIST, op, file, line);
    if (list->u.list.kind != kind) {
        runtime_error(file, line, "%s with a mismatched list element type", op);
    }
    check_list_index(list, index, file, line, op);
}

long long suru_list_at_int(const SuruList *list, long long index,
                           const char *file, long long line) {
    check_list_access(list, SURU_KIND_INT, index, file, line, "list index");
    return ((const long long *)list->u.list.elements)[index];
}

const char *suru_list_at_text(const SuruList *list, long long index,
                              const char *file, long long line) {
    check_list_access(list, SURU_KIND_TEXT, index, file, line, "list index");
    return ((const char *const *)list->u.list.elements)[index];
}

long long suru_list_at_bool(const SuruList *list, long long index,
                            const char *file, long long line) {
    check_list_access(list, SURU_KIND_BOOL, index, file, line, "list index");
    return ((const long long *)list->u.list.elements)[index];
}

static void list_grow(SuruList *list, long long need) {
    if (need <= list->u.list.capacity) return;
    long long newcap = list->u.list.capacity ? list->u.list.capacity : 4;
    while (newcap < need) newcap *= 2;
    size_t es = scalar_size(list->u.list.kind);
    void *newel = checked_alloc((size_t)newcap, es);
    if (list->u.list.length > 0) {
        memcpy(newel, list->u.list.elements,
               (size_t)list->u.list.length * es);
    }
    checked_free(list->u.list.elements);
    list->u.list.elements = newel;
    list->u.list.capacity = newcap;
}

static void list_append_common(SuruList *list, SuruValueKind kind,
                               long long iv, const char *sv) {
    require_object(list, SURU_OBJECT_LIST, "append", NULL, 0);
    if (list->u.list.kind != kind) {
        runtime_error(NULL, 0, "append with a mismatched list element type");
    }
    require_unique(list, "append");
    list_grow(list, list->u.list.length + 1);
    if (kind == SURU_KIND_TEXT) {
        ((const char **)list->u.list.elements)[list->u.list.length] = sv;
    } else {
        ((long long *)list->u.list.elements)[list->u.list.length] =
            normalize_i64(kind, iv);
    }
    list->u.list.length++;
}

void suru_list_append_int(SuruList *list, long long value) {
    list_append_common(list, SURU_KIND_INT, value, NULL);
}

void suru_list_append_text(SuruList *list, const char *value) {
    list_append_common(list, SURU_KIND_TEXT, 0, value);
}

void suru_list_append_bool(SuruList *list, long long value) {
    list_append_common(list, SURU_KIND_BOOL, value, NULL);
}

static void list_replace_common(SuruList *list, SuruValueKind kind,
                                long long index, long long iv, const char *sv,
                                const char *file, long long line) {
    check_list_access(list, kind, index, file, line, "list replace");
    require_unique(list, "replace");
    if (kind == SURU_KIND_TEXT) {
        ((const char **)list->u.list.elements)[index] = sv;
    } else {
        ((long long *)list->u.list.elements)[index] = normalize_i64(kind, iv);
    }
}

void suru_list_replace_int(SuruList *list, long long index, long long value,
                           const char *file, long long line) {
    list_replace_common(list, SURU_KIND_INT, index, value, NULL, file, line);
}

void suru_list_replace_text(SuruList *list, long long index, const char *value,
                            const char *file, long long line) {
    list_replace_common(list, SURU_KIND_TEXT, index, 0, value, file, line);
}

void suru_list_replace_bool(SuruList *list, long long index, long long value,
                            const char *file, long long line) {
    list_replace_common(list, SURU_KIND_BOOL, index, value, NULL, file, line);
}

void suru_list_remove(SuruList *list, long long index,
                      const char *file, long long line) {
    check_list_index(list, index, file, line, "list remove");
    require_unique(list, "remove");
    size_t es = scalar_size(list->u.list.kind);
    char *base = (char *)list->u.list.elements;
    if (index + 1 < list->u.list.length) {
        memmove(base + (size_t)index * es,
                base + (size_t)(index + 1) * es,
                (size_t)(list->u.list.length - index - 1) * es);
    }
    list->u.list.length--;
}

/* ------------------------------------------------------------------ */
/*  Maps                                                                */
/* ------------------------------------------------------------------ */
static SuruValueKind kind_check(SuruValueKind k, const char *what) {
    if (k != SURU_KIND_INT && k != SURU_KIND_TEXT && k != SURU_KIND_BOOL) {
        runtime_error(NULL, 0, "invalid %s kind", what);
    }
    return k;
}

SuruMap *suru_map_empty(SuruValueKind key_kind, SuruValueKind value_kind) {
    kind_check(key_kind, "map key");
    kind_check(value_kind, "map value");
    SuruObject *o = object_new(SURU_OBJECT_MAP);
    o->u.map.key_kind = key_kind;
    o->u.map.value_kind = value_kind;
    return o;
}

long long suru_map_length(const SuruMap *map) {
    require_object(map, SURU_OBJECT_MAP, "length", NULL, 0);
    return map->u.map.length;
}

static void map_reserve_entries(SuruMap *map, long long need) {
    if (need <= map->u.map.capacity) return;
    long long newcap = map->u.map.capacity ? map->u.map.capacity : 4;
    while (newcap < need) newcap *= 2;
    SuruMapEntry *entries = (SuruMapEntry *)checked_alloc(
        (size_t)newcap, sizeof(SuruMapEntry));
    if (map->u.map.length > 0) {
        memcpy(entries, map->u.map.entries,
               (size_t)map->u.map.length * sizeof(SuruMapEntry));
    }
    checked_free(map->u.map.entries);
    map->u.map.entries = entries;
    map->u.map.capacity = newcap;
}

static void map_rebuild_buckets(SuruMap *map) {
    long long needed = map->u.map.length + 1;
    long long cap = map->u.map.bucket_capacity ? map->u.map.bucket_capacity : 16;
    while (cap * 3 / 4 < needed) cap *= 2;

    if (cap != map->u.map.bucket_capacity) {
        checked_free(map->u.map.buckets);
        map->u.map.buckets = (long long *)checked_alloc(
            (size_t)cap, sizeof(long long));
        map->u.map.bucket_capacity = cap;
    }
    for (long long i = 0; i < map->u.map.bucket_capacity; i++) {
        map->u.map.buckets[i] = -1;
    }
    long long mask = map->u.map.bucket_capacity - 1;
    for (long long e = 0; e < map->u.map.length; e++) {
        const SuruMapEntry *entry = &map->u.map.entries[e];
        uint64_t h = (map->u.map.key_kind == SURU_KIND_TEXT)
                         ? hash_text(entry->key_s)
                         : hash_i64(entry->key_i);
        long long idx = (long long)(h & (uint64_t)mask);
        while (map->u.map.buckets[idx] != -1) {
            idx = (idx + 1) & mask;
        }
        map->u.map.buckets[idx] = e;
    }
}

static int map_key_matches(const SuruMap *map, const SuruMapEntry *entry,
                           long long key_i, const char *key_s) {
    if (map->u.map.key_kind == SURU_KIND_TEXT) {
        return entry->key_s && key_s && strcmp(entry->key_s, key_s) == 0;
    }
    return entry->key_i == normalize_i64(map->u.map.key_kind, key_i);
}

static long long map_find(const SuruMap *map, long long key_i, const char *key_s) {
    if (map->u.map.bucket_capacity == 0) return -1;
    uint64_t h = (map->u.map.key_kind == SURU_KIND_TEXT)
                     ? hash_text(key_s)
                     : hash_i64(key_i);
    long long mask = map->u.map.bucket_capacity - 1;
    long long idx = (long long)(h & (uint64_t)mask);
    for (long long probe = 0; probe < map->u.map.bucket_capacity; probe++) {
        long long slot = map->u.map.buckets[idx];
        if (slot == -1) return -1;
        if (slot >= 0 &&
            map_key_matches(map, &map->u.map.entries[slot], key_i, key_s)) {
            return slot;
        }
        idx = (idx + 1) & mask;
    }
    return -1;
}

static void map_require_key_text(const SuruMap *map, const char *key_s) {
    require_object(map, SURU_OBJECT_MAP, "map operation", NULL, 0);
    if (map->u.map.key_kind == SURU_KIND_TEXT) {
        if (!key_s) runtime_error(NULL, 0, "null text map key");
    } else {
        runtime_error(NULL, 0, "text key used with a non-text-key map");
    }
}

static void map_require_key_i(const SuruMap *map) {
    require_object(map, SURU_OBJECT_MAP, "map operation", NULL, 0);
    if (map->u.map.key_kind == SURU_KIND_TEXT) {
        runtime_error(NULL, 0, "integer key used with a text-key map");
    }
}

static void map_require_value_i(const SuruMap *map) {
    if (map->u.map.value_kind == SURU_KIND_TEXT) {
        runtime_error(NULL, 0, "integer value used with a text-valued map");
    }
}

static void map_require_value_t(const SuruMap *map) {
    if (map->u.map.value_kind != SURU_KIND_TEXT) {
        runtime_error(NULL, 0, "text value used with a non-text-valued map");
    }
}

static void map_insert_common(SuruMap *map, long long key_i, const char *key_s,
                              long long val_i, const char *val_s,
                              const char *file, long long line) {
    require_object(map, SURU_OBJECT_MAP, "insert", file, line);
    if (map_find(map, key_i, key_s) >= 0) {
        runtime_error(file, line, "insert of a duplicate map key");
    }
    map_reserve_entries(map, map->u.map.length + 1);
    SuruMapEntry *e = &map->u.map.entries[map->u.map.length];
    e->key_i = normalize_i64(map->u.map.key_kind, key_i);
    e->key_s = key_s;
    e->val_i = normalize_i64(map->u.map.value_kind, val_i);
    e->val_s = val_s;
    map->u.map.length++;
    map_rebuild_buckets(map);
}

static void map_replace_common(SuruMap *map, long long key_i, const char *key_s,
                               long long val_i, const char *val_s,
                               const char *file, long long line) {
    require_object(map, SURU_OBJECT_MAP, "replace", file, line);
    long long slot = map_find(map, key_i, key_s);
    if (slot < 0) {
        runtime_error(file, line, "replace of a missing map key");
    }
    SuruMapEntry *e = &map->u.map.entries[slot];
    e->val_i = normalize_i64(map->u.map.value_kind, val_i);
    e->val_s = val_s;
}

static void map_remove_common(SuruMap *map, long long key_i, const char *key_s,
                              const char *file, long long line) {
    require_object(map, SURU_OBJECT_MAP, "remove", file, line);
    long long slot = map_find(map, key_i, key_s);
    if (slot < 0) {
        runtime_error(file, line, "remove of a missing map key");
    }
    if (slot + 1 < map->u.map.length) {
        memmove(&map->u.map.entries[slot], &map->u.map.entries[slot + 1],
                (size_t)(map->u.map.length - slot - 1) * sizeof(SuruMapEntry));
    }
    map->u.map.length--;
    map_rebuild_buckets(map);
}

static long long map_get_i_common(SuruMap *map, long long key_i,
                                  const char *key_s,
                                  const char *file, long long line) {
    require_object(map, SURU_OBJECT_MAP, "get", file, line);
    long long slot = map_find(map, key_i, key_s);
    if (slot < 0) runtime_error(file, line, "get of a missing map key");
    return map->u.map.entries[slot].val_i;
}

static const char *map_get_t_common(SuruMap *map, long long key_i,
                                    const char *key_s,
                                    const char *file, long long line) {
    require_object(map, SURU_OBJECT_MAP, "get", file, line);
    long long slot = map_find(map, key_i, key_s);
    if (slot < 0) runtime_error(file, line, "get of a missing map key");
    return map->u.map.entries[slot].val_s;
}

/* --- contains --- */
long long suru_map_contains_i(SuruMap *map, long long key) {
    map_require_key_i(map);
    return map_find(map, key, NULL) >= 0;
}
long long suru_map_contains_t(SuruMap *map, const char *key) {
    map_require_key_text(map, key);
    return map_find(map, 0, key) >= 0;
}

/* --- get --- */
long long suru_map_get_i(SuruMap *map, long long key,
                         const char *file, long long line) {
    map_require_key_i(map);
    map_require_value_i(map);
    return map_get_i_common(map, key, NULL, file, line);
}
const char *suru_map_get_t(SuruMap *map, long long key,
                           const char *file, long long line) {
    map_require_key_i(map);
    map_require_value_t(map);
    return map_get_t_common(map, key, NULL, file, line);
}

/* --- insert --- */
void suru_map_insert_ii(SuruMap *map, long long key, long long value,
                        const char *file, long long line) {
    map_require_key_i(map); map_require_value_i(map);
    map_insert_common(map, key, NULL, value, NULL, file, line);
}
void suru_map_insert_it(SuruMap *map, long long key, const char *value,
                        const char *file, long long line) {
    map_require_key_i(map); map_require_value_t(map);
    map_insert_common(map, key, NULL, 0, value, file, line);
}
void suru_map_insert_ti(SuruMap *map, const char *key, long long value,
                        const char *file, long long line) {
    map_require_key_text(map, key); map_require_value_i(map);
    map_insert_common(map, 0, key, value, NULL, file, line);
}
void suru_map_insert_tt(SuruMap *map, const char *key, const char *value,
                        const char *file, long long line) {
    map_require_key_text(map, key); map_require_value_t(map);
    map_insert_common(map, 0, key, 0, value, file, line);
}

/* --- replace --- */
void suru_map_replace_ii(SuruMap *map, long long key, long long value,
                         const char *file, long long line) {
    map_require_key_i(map); map_require_value_i(map);
    map_replace_common(map, key, NULL, value, NULL, file, line);
}
void suru_map_replace_it(SuruMap *map, long long key, const char *value,
                         const char *file, long long line) {
    map_require_key_i(map); map_require_value_t(map);
    map_replace_common(map, key, NULL, 0, value, file, line);
}
void suru_map_replace_ti(SuruMap *map, const char *key, long long value,
                         const char *file, long long line) {
    map_require_key_text(map, key); map_require_value_i(map);
    map_replace_common(map, 0, key, value, NULL, file, line);
}
void suru_map_replace_tt(SuruMap *map, const char *key, const char *value,
                         const char *file, long long line) {
    map_require_key_text(map, key); map_require_value_t(map);
    map_replace_common(map, 0, key, 0, value, file, line);
}

/* --- remove --- */
void suru_map_remove_i(SuruMap *map, long long key,
                       const char *file, long long line) {
    map_require_key_i(map);
    map_remove_common(map, key, NULL, file, line);
}
void suru_map_remove_t(SuruMap *map, const char *key,
                       const char *file, long long line) {
    map_require_key_text(map, key);
    map_remove_common(map, 0, key, file, line);
}

/* ------------------------------------------------------------------ */
/*  Copy-on-write cloning                                               */
/* ------------------------------------------------------------------ */
static SuruObject *object_clone(const SuruObject *src) {
    if (!src) return NULL;
    if (src->object_kind == SURU_OBJECT_LIST) {
        SuruList *copy = list_new(src->u.list.kind, src->u.list.length,
                                  src->u.list.elements);
        return copy;
    }
    SuruMap *copy = suru_map_empty(src->u.map.key_kind, src->u.map.value_kind);
    if (src->u.map.length > 0) {
        map_reserve_entries(copy, src->u.map.length);
        memcpy(copy->u.map.entries, src->u.map.entries,
               (size_t)src->u.map.length * sizeof(SuruMapEntry));
        copy->u.map.length = src->u.map.length;
        map_rebuild_buckets(copy);
    }
    return copy;
}

/* ------------------------------------------------------------------ */
/*  Mutation preparation                                               */
/* ------------------------------------------------------------------ */
SuruObject *suru_prepare_mutation(SuruObject **slot) {
    if (!slot || !*slot) {
        runtime_error(NULL, 0, "mutation of a null collection");
    }
    SuruObject *old = *slot;
    if (old->refs == 1) return old;
    SuruObject *clone = object_clone(old);
    *slot = clone;
    suru_release(old);
    return clone;
}
