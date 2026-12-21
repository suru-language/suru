#ifndef SURU_RUNTIME_H
#define SURU_RUNTIME_H

/*
 * SURU runtime interface (0.5).
 *
 * Reference-counted immutable values. Lists, sets, maps, and Text are
 * SuruObject kinds; scalars (Int, Bool) are immediate. Containers own their
 * elements/keys/values and retain reference-typed children.
 *
 * Ownership contract: constructors and the element accessors return owned
 * references for Text/List/Set/Map and increment the count; callers release
 * exactly once. Mutation functions consume the value they insert (they
 * retain it internally) and callers release their own reference afterwards.
 */

typedef struct SuruObject SuruObject;
typedef SuruObject SuruList;
typedef SuruObject SuruMap;
typedef SuruObject SuruSet;
typedef SuruObject SuruText;

typedef enum {
    SURU_KIND_INT = 1,
    SURU_KIND_TEXT = 2,
    SURU_KIND_BOOL = 3,
    SURU_KIND_LIST = 4,
    SURU_KIND_MAP = 5,
    SURU_KIND_SET = 6
} SuruValueKind;

/* ---- process lifecycle ---- */
void suru_runtime_init(void);
void suru_runtime_shutdown(void);
long long suru_runtime_live_allocations(void);
void suru_test_alloc_fail_after(long long n);

/* ---- process arguments and exit (0.9) ---- */
void suru_runtime_set_args(int argc, char **argv);
long long suru_args_count(void);
SuruText *suru_arg_text(long long index, const char *file, long long line);
void suru_fail_with(long long code, const SuruText *message);
long long suru_file_exists(const SuruText *path);
long long suru_char_code(const SuruText *t, const char *file, long long line);

/* ---- reference management (Text/List/Map/Set) ---- */
void suru_retain(SuruObject *object);
void suru_release(SuruObject *object);
SuruObject *suru_prepare_mutation(SuruObject **slot);

/* ---- output ---- */
void suru_show_int(long long value);
void suru_show_bool(int value);
void suru_show_text(const SuruText *text);
void suru_show_list(const SuruList *list);
void suru_show_map(const SuruMap *map);
void suru_show_set(const SuruSet *set);

/* ---- length (List/Map/Set counts; Text code points) ---- */
long long suru_list_length(const SuruList *list);
long long suru_map_length(const SuruMap *map);
long long suru_set_length(const SuruSet *set);
long long suru_text_length(const SuruText *text);

/* ---- Text ---- */
SuruText *suru_text_from_cstr(const char *bytes);
SuruText *suru_text_join(const SuruText *a, const SuruText *b);
SuruText *suru_text_of_int(long long value);
SuruText *suru_text_of_bool(int value);

/* ---- List construction and access ---- */
SuruList *suru_list_int(long long count, const long long *values);
SuruList *suru_list_bool(long long count, const long long *values);
SuruList *suru_list_text(long long count, SuruText *const *values);
SuruList *suru_list_ref(long long count, SuruObject *const *values);
SuruList *suru_list_ref_kind(int element_kind, long long count,
                             SuruObject *const *values);

long long suru_list_at_int(const SuruList *list, long long index,
                           const char *file, long long line);
long long suru_list_at_bool(const SuruList *list, long long index,
                            const char *file, long long line);
SuruText *suru_list_at_text(const SuruList *list, long long index,
                            const char *file, long long line);
SuruObject *suru_list_at_ref(const SuruList *list, long long index,
                             const char *file, long long line);

void suru_list_append_int(SuruList *list, long long value);
void suru_list_append_bool(SuruList *list, long long value);
void suru_list_append_text(SuruList *list, SuruText *value);
void suru_list_append_ref(SuruList *list, SuruObject *value);

void suru_list_replace_int(SuruList *list, long long index, long long value,
                           const char *file, long long line);
void suru_list_replace_bool(SuruList *list, long long index, long long value,
                            const char *file, long long line);
void suru_list_replace_text(SuruList *list, long long index, SuruText *value,
                            const char *file, long long line);
void suru_list_replace_ref(SuruList *list, long long index, SuruObject *value,
                           const char *file, long long line);

void suru_list_remove(SuruList *list, long long index,
                      const char *file, long long line);

/* ---- Set ---- */
SuruSet *suru_set_empty(SuruValueKind element_kind);
SuruSet *suru_set_union(const SuruSet *a, const SuruSet *b);
SuruSet *suru_set_intersection(const SuruSet *a, const SuruSet *b);
SuruSet *suru_set_difference(const SuruSet *a, const SuruSet *b);

SuruList *suru_set_sorted(const SuruSet *set);
SuruList *suru_map_sorted_keys(const SuruMap *map);
SuruText *suru_text_at(const SuruText *t, long long index,
                       const char *file, long long line);
SuruText *suru_text_read_file(const SuruText *path,
                              const char *file, long long line);
SuruText *suru_text_gather(const SuruList *list);
long long suru_text_byte_length(const SuruText *t);
SuruText *suru_text_char_at_byte(const SuruText *t, long long offset,
                                 const char *file, long long line);
long long suru_text_advance(const SuruText *t, long long offset);
void suru_global_uninitialized(const char *name, const char *file,
                               long long line);

long long suru_set_at_int(const SuruSet *set, long long index,
                          const char *file, long long line);
long long suru_set_at_bool(const SuruSet *set, long long index,
                           const char *file, long long line);
SuruText *suru_set_at_text(const SuruSet *set, long long index,
                           const char *file, long long line);
SuruObject *suru_set_at_ref(const SuruSet *set, long long index,
                            const char *file, long long line);

void suru_set_add_int(SuruSet *set, long long value);
void suru_set_add_bool(SuruSet *set, long long value);
void suru_set_add_text(SuruSet *set, SuruText *value);
void suru_set_add_ref(SuruSet *set, SuruObject *value);

void suru_set_discard_int(SuruSet *set, long long value);
void suru_set_discard_bool(SuruSet *set, long long value);
void suru_set_discard_text(SuruSet *set, SuruText *value);
void suru_set_discard_ref(SuruSet *set, SuruObject *value);

long long suru_set_contains_int(const SuruSet *set, long long value);
long long suru_set_contains_bool(const SuruSet *set, long long value);
long long suru_set_contains_text(const SuruSet *set, const SuruText *value);
long long suru_set_contains_ref(const SuruSet *set, const SuruObject *value);

/* ---- Map ---- */
SuruMap *suru_map_empty(SuruValueKind key_kind, SuruValueKind value_kind);

long long suru_map_contains(SuruMap *map, long long key_i, const char *key_s);
void suru_map_get(SuruMap *map, long long key_i, const char *key_s,
                  long long *out_i, void **out_s,
                  const char *file, long long line);
void suru_map_insert(SuruMap *map, long long key_i, const char *key_s,
                     long long val_i, const char *val_s,
                     const char *file, long long line);
void suru_map_replace(SuruMap *map, long long key_i, const char *key_s,
                      long long val_i, const char *val_s,
                      const char *file, long long line);
void suru_map_remove(SuruMap *map, long long key_i, const char *key_s,
                     const char *file, long long line);

/* Iteration: keys in insertion order; reference keys are retained. */
void suru_map_key_at(SuruMap *map, long long index,
                     long long *out_i, void **out_s,
                     const char *file, long long line);

/* ---- structural equality for reference kinds and scalars ---- */
long long suru_equal_int(long long a, long long b);
long long suru_equal_bool(long long a, long long b);
long long suru_equal_ref(int kind, const SuruObject *a, const SuruObject *b);

#endif /* SURU_RUNTIME_H */
