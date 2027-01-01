#ifndef SURU_BOUNDED_COLL_H
#define SURU_BOUNDED_COLL_H

/* SURU 0.20 bounded fixed-capacity primitive Map/Set runtime (internal). */

/* Map of Int to Int / Map of Int to Bool.
 * Layout: i64 header[2] = {len, cap}; entries at header+2 as i64[cap*2]
 * (key, value pairs in insertion order). key_bool/val_bool select canonical
 * 0/1 Bool validation. */
int suru_bounded_map_try_init(void *storage, long long cap,
                              int key_bool, int val_bool);
int suru_bounded_map_try_len(const void *storage, long long *out);
int suru_bounded_map_try_contains(const void *storage, long long key,
                                  int key_bool, long long *out);
int suru_bounded_map_try_get(const void *storage, long long key,
                             int key_bool, long long *out);
int suru_bounded_map_try_insert(void *storage, long long key, int key_bool,
                                long long value, int val_bool);
int suru_bounded_map_try_replace(void *storage, long long key, int key_bool,
                                 long long value, int val_bool);
int suru_bounded_map_try_remove(void *storage, long long key, int key_bool);
int suru_bounded_map_try_key_at(const void *storage, long long index,
                                long long *out);
int suru_bounded_map_try_equal(const void *a, const void *b,
                               int key_bool, int val_bool, long long *out);
int suru_bounded_map_try_sorted_keys(const void *map, int key_bool,
                                     int val_bool, void *out,
                                     long long out_cap);

void suru_bounded_map_init(void *storage, long long cap,
                           int key_bool, int val_bool);
long long suru_bounded_map_len(const void *storage);
long long suru_bounded_map_contains(const void *storage, long long key,
                                    int key_bool);
long long suru_bounded_map_get(const void *storage, long long key,
                               int key_bool);
void suru_bounded_map_insert(void *storage, long long key, int key_bool,
                             long long value, int val_bool);
void suru_bounded_map_replace(void *storage, long long key, int key_bool,
                              long long value, int val_bool);
void suru_bounded_map_remove(void *storage, long long key, int key_bool);
long long suru_bounded_map_key_at(const void *storage, long long index);
long long suru_bounded_map_equal(const void *a, const void *b,
                                 int key_bool, int val_bool);
void suru_bounded_map_sorted_keys(const void *map, int key_bool, int val_bool,
                                  void *out, long long out_cap);

/* Set of Int / Set of Bool.
 * Layout: i64 header[2] = {len, cap}; elements at header+2 as i64[cap] in
 * insertion order. Duplicate adds collapse; discards of absent elements are
 * no-ops. */
int suru_bounded_set_try_init(void *storage, long long cap, int elem_bool);
int suru_bounded_set_try_len(const void *storage, long long *out);
int suru_bounded_set_try_contains(const void *storage, long long value,
                                  int elem_bool, long long *out);
int suru_bounded_set_try_add(void *storage, long long value, int elem_bool);
int suru_bounded_set_try_discard(void *storage, long long value,
                                 int elem_bool);
int suru_bounded_set_try_at(const void *storage, long long index,
                            long long *out);
int suru_bounded_set_try_equal(const void *a, const void *b, int elem_bool,
                               long long *out);
int suru_bounded_set_try_union(const void *a, const void *b, int elem_bool,
                               void *out, long long out_cap);
int suru_bounded_set_try_intersection(const void *a, const void *b,
                                      int elem_bool, void *out,
                                      long long out_cap);
int suru_bounded_set_try_difference(const void *a, const void *b,
                                    int elem_bool, void *out,
                                    long long out_cap);
int suru_bounded_set_try_sorted(const void *set, int elem_bool, void *out,
                                long long out_cap);

void suru_bounded_set_init(void *storage, long long cap, int elem_bool);
long long suru_bounded_set_len(const void *storage);
long long suru_bounded_set_contains(const void *storage, long long value,
                                    int elem_bool);
void suru_bounded_set_add(void *storage, long long value, int elem_bool);
void suru_bounded_set_discard(void *storage, long long value, int elem_bool);
long long suru_bounded_set_at(const void *storage, long long index);
long long suru_bounded_set_equal(const void *a, const void *b,
                                 int elem_bool);
void suru_bounded_set_union(void *out, long long out_cap, int elem_bool,
                            const void *a, const void *b);
void suru_bounded_set_intersection(void *out, long long out_cap,
                                   int elem_bool, const void *a,
                                   const void *b);
void suru_bounded_set_difference(void *out, long long out_cap, int elem_bool,
                                 const void *a, const void *b);
void suru_bounded_set_sorted(const void *set, int elem_bool, void *out,
                             long long out_cap);

#endif /* SURU_BOUNDED_COLL_H */
