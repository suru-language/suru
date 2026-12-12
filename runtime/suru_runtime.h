#ifndef SURU_RUNTIME_H
#define SURU_RUNTIME_H

/*
 * SURU runtime interface (0.4).
 *
 * Called by generated code. Contains no LLVM types.
 *
 * Memory: reference counting with copy-on-write value semantics.
 * Collections are reclaimed deterministically when their last reference is
 * released. See docs/decisions/2026-12-12_memory-management.md.
 */

/* Scalar element/key/value kinds stored inside collections. */
typedef enum {
    SURU_KIND_INT = 1,
    SURU_KIND_TEXT = 2,
    SURU_KIND_BOOL = 3
} SuruValueKind;

typedef struct SuruObject SuruObject;
typedef SuruObject SuruList;
typedef SuruObject SuruMap;

/* ---- process lifecycle (called by generated entry code) ---- */
void suru_runtime_init(void);
void suru_runtime_shutdown(void);
long long suru_runtime_live_allocations(void);

/* Testing hook (not language API): make the Nth allocation fail.
 * n < 0 disables. Resets the allocation counter. */
void suru_test_alloc_fail_after(long long n);

/* ---- reference management ---- */
void suru_retain(SuruObject *object);
void suru_release(SuruObject *object);

/* Ensure *slot has unique storage (clone if shared) and return it.
 * The returned pointer is borrowed from the slot; the slot keeps ownership. */
SuruObject *suru_prepare_mutation(SuruObject **slot);

/* ---- output ---- */
void suru_show_int(long long value);
void suru_show_text(const char *value);
void suru_show_bool(int value);
void suru_show_list(const SuruList *list);
void suru_show_map(const SuruMap *map);

/* ---- list construction (copies `count` elements) ---- */
SuruList *suru_list_int(long long count, const long long *values);
SuruList *suru_list_text(long long count, const char *const *values);
SuruList *suru_list_bool(long long count, const long long *values);

/* ---- length ---- */
long long suru_list_length(const SuruList *list);
long long suru_map_length(const SuruMap *map);

/* ---- checked zero-based list access ---- */
long long suru_list_at_int(const SuruList *list, long long index,
                           const char *file, long long line);
const char *suru_list_at_text(const SuruList *list, long long index,
                              const char *file, long long line);
long long suru_list_at_bool(const SuruList *list, long long index,
                            const char *file, long long line);

/* ---- list mutation (target must be unique; prepared by caller) ---- */
void suru_list_append_int(SuruList *list, long long value);
void suru_list_append_text(SuruList *list, const char *value);
void suru_list_append_bool(SuruList *list, long long value);
void suru_list_replace_int(SuruList *list, long long index, long long value,
                           const char *file, long long line);
void suru_list_replace_text(SuruList *list, long long index, const char *value,
                            const char *file, long long line);
void suru_list_replace_bool(SuruList *list, long long index, long long value,
                            const char *file, long long line);
void suru_list_remove(SuruList *list, long long index,
                      const char *file, long long line);

/* ---- map construction and access ---- */
SuruMap *suru_map_empty(SuruValueKind key_kind, SuruValueKind value_kind);

long long suru_map_contains_i(SuruMap *map, long long key);
long long suru_map_contains_t(SuruMap *map, const char *key);

long long suru_map_get_i(SuruMap *map, long long key,
                         const char *file, long long line);
const char *suru_map_get_t(SuruMap *map, long long key,
                           const char *file, long long line);

void suru_map_insert_ii(SuruMap *map, long long key, long long value,
                        const char *file, long long line);
void suru_map_insert_it(SuruMap *map, long long key, const char *value,
                        const char *file, long long line);
void suru_map_insert_ti(SuruMap *map, const char *key, long long value,
                        const char *file, long long line);
void suru_map_insert_tt(SuruMap *map, const char *key, const char *value,
                        const char *file, long long line);

void suru_map_replace_ii(SuruMap *map, long long key, long long value,
                         const char *file, long long line);
void suru_map_replace_it(SuruMap *map, long long key, const char *value,
                         const char *file, long long line);
void suru_map_replace_ti(SuruMap *map, const char *key, long long value,
                         const char *file, long long line);
void suru_map_replace_tt(SuruMap *map, const char *key, const char *value,
                         const char *file, long long line);

void suru_map_remove_i(SuruMap *map, long long key,
                       const char *file, long long line);
void suru_map_remove_t(SuruMap *map, const char *key,
                       const char *file, long long line);

#endif /* SURU_RUNTIME_H */
