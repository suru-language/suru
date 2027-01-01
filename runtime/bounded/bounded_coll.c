/* SURU 0.20 bounded fixed-capacity primitive Map/Set runtime (allocation-free).
 * Dense insertion-order storage; no heap allocation and no legacy runtime. */
#include "bounded_coll.h"
#include "bounded_runtime.h"

#define BND_COLL_MAX_CAP 1048576LL

static int bnd_coll_bool_value(long long v) { return v == 0 || v == 1; }

static int bnd_coll_flag(int flag) { return flag == 0 || flag == 1; }
static int bnd_set_out_validate(void *out, long long out_cap);

static int bnd_map_validate(const void *storage, int key_bool, int val_bool,
                            const long long **data, long long *len,
                            long long *cap) {
    if (!storage) return SURU_BND_ERR_INVALID_ACCESS;
    if (!bnd_coll_flag(key_bool) || !bnd_coll_flag(val_bool))
        return SURU_BND_ERR_INVALID_ELEMENT;
    const long long *h = (const long long *)storage;
    long long l = h[0];
    long long c = h[1];
    if (c < 0 || c > BND_COLL_MAX_CAP) return SURU_BND_ERR_INVALID_CAPACITY;
    if (l < 0 || l > c) return SURU_BND_ERR_INVALID_ACCESS;
    if (data) *data = h + 2;
    if (len) *len = l;
    if (cap) *cap = c;
    return SURU_BND_OK;
}

static int bnd_set_validate(const void *storage, int elem_bool,
                            const long long **data, long long *len,
                            long long *cap) {
    if (!storage) return SURU_BND_ERR_INVALID_ACCESS;
    if (!bnd_coll_flag(elem_bool)) return SURU_BND_ERR_INVALID_ELEMENT;
    const long long *h = (const long long *)storage;
    long long l = h[0];
    long long c = h[1];
    if (c < 0 || c > BND_COLL_MAX_CAP) return SURU_BND_ERR_INVALID_CAPACITY;
    if (l < 0 || l > c) return SURU_BND_ERR_INVALID_ACCESS;
    if (data) *data = h + 2;
    if (len) *len = l;
    if (cap) *cap = c;
    return SURU_BND_OK;
}

static int bnd_map_check_entry(const long long *data, long long i,
                               int key_bool, int val_bool) {
    if (key_bool && !bnd_coll_bool_value(data[i * 2]))
        return SURU_BND_ERR_INVALID_ELEMENT;
    if (val_bool && !bnd_coll_bool_value(data[i * 2 + 1]))
        return SURU_BND_ERR_INVALID_ELEMENT;
    return SURU_BND_OK;
}

static int bnd_set_check_entry(const long long *data, long long i,
                               int elem_bool) {
    if (elem_bool && !bnd_coll_bool_value(data[i]))
        return SURU_BND_ERR_INVALID_ELEMENT;
    return SURU_BND_OK;
}

static int bnd_map_find(const long long *data, long long len, long long key,
                        int key_bool, int val_bool, long long *idx_out) {
    for (long long i = 0; i < len; i++) {
        int st = bnd_map_check_entry(data, i, key_bool, val_bool);
        if (st != SURU_BND_OK) return st;
        if (data[i * 2] == key) {
            if (idx_out) *idx_out = i;
            return SURU_BND_OK;
        }
    }
    if (idx_out) *idx_out = -1;
    return SURU_BND_OK;
}

static int bnd_set_find(const long long *data, long long len, long long value,
                        int elem_bool, long long *idx_out) {
    for (long long i = 0; i < len; i++) {
        int st = bnd_set_check_entry(data, i, elem_bool);
        if (st != SURU_BND_OK) return st;
        if (data[i] == value) {
            if (idx_out) *idx_out = i;
            return SURU_BND_OK;
        }
    }
    if (idx_out) *idx_out = -1;
    return SURU_BND_OK;
}

/* ---------------- Map ---------------- */

int suru_bounded_map_try_init(void *storage, long long cap, int key_bool,
                              int val_bool) {
    if (!storage) return SURU_BND_ERR_INVALID_ACCESS;
    if (!bnd_coll_flag(key_bool) || !bnd_coll_flag(val_bool))
        return SURU_BND_ERR_INVALID_ELEMENT;
    if (cap < 0 || cap > BND_COLL_MAX_CAP)
        return SURU_BND_ERR_INVALID_CAPACITY;
    long long *h = (long long *)storage;
    h[0] = 0;
    h[1] = cap;
    return SURU_BND_OK;
}

int suru_bounded_map_try_len(const void *storage, long long *out) {
    long long len = 0;
    int st = bnd_map_validate(storage, 0, 0, NULL, &len, NULL);
    if (st != SURU_BND_OK) return st;
    if (out) *out = len;
    return SURU_BND_OK;
}

int suru_bounded_map_try_contains(const void *storage, long long key,
                                  int key_bool, long long *out) {
    const long long *data = NULL;
    long long len = 0;
    int st = bnd_map_validate(storage, key_bool, 0, &data, &len, NULL);
    if (st != SURU_BND_OK) return st;
    if (key_bool && !bnd_coll_bool_value(key))
        return SURU_BND_ERR_INVALID_ELEMENT;
    long long idx = -1;
    st = bnd_map_find(data, len, key, key_bool, 0, &idx);
    if (st != SURU_BND_OK) return st;
    if (out) *out = idx >= 0 ? 1 : 0;
    return SURU_BND_OK;
}

int suru_bounded_map_try_get(const void *storage, long long key,
                             int key_bool, long long *out) {
    const long long *data = NULL;
    long long len = 0;
    int st = bnd_map_validate(storage, key_bool, 0, &data, &len, NULL);
    if (st != SURU_BND_OK) return st;
    if (key_bool && !bnd_coll_bool_value(key))
        return SURU_BND_ERR_INVALID_ELEMENT;
    for (long long i = 0; i < len; i++) {
        if (key_bool && !bnd_coll_bool_value(data[i * 2]))
            return SURU_BND_ERR_INVALID_ELEMENT;
        if (data[i * 2] == key) {
            if (out) *out = data[i * 2 + 1];
            return SURU_BND_OK;
        }
    }
    return SURU_BND_ERR_MAP_MISSING_KEY;
}

int suru_bounded_map_try_insert(void *storage, long long key, int key_bool,
                                long long value, int val_bool) {
    const long long *data = NULL;
    long long len = 0, cap = 0;
    int st = bnd_map_validate(storage, key_bool, val_bool, &data, &len, &cap);
    if (st != SURU_BND_OK) return st;
    if (key_bool && !bnd_coll_bool_value(key))
        return SURU_BND_ERR_INVALID_ELEMENT;
    if (val_bool && !bnd_coll_bool_value(value))
        return SURU_BND_ERR_INVALID_ELEMENT;
    long long idx = -1;
    st = bnd_map_find(data, len, key, key_bool, val_bool, &idx);
    if (st != SURU_BND_OK) return st;
    if (idx >= 0) return SURU_BND_ERR_MAP_DUPLICATE_KEY;
    if (len >= cap) return SURU_BND_ERR_CAPACITY_EXHAUSTED;
    long long *h = (long long *)storage;
    h[2 + len * 2] = key;
    h[2 + len * 2 + 1] = value;
    h[0] = len + 1;
    return SURU_BND_OK;
}

int suru_bounded_map_try_replace(void *storage, long long key, int key_bool,
                                 long long value, int val_bool) {
    const long long *data = NULL;
    long long len = 0;
    int st = bnd_map_validate(storage, key_bool, val_bool, &data, &len, NULL);
    if (st != SURU_BND_OK) return st;
    if (key_bool && !bnd_coll_bool_value(key))
        return SURU_BND_ERR_INVALID_ELEMENT;
    if (val_bool && !bnd_coll_bool_value(value))
        return SURU_BND_ERR_INVALID_ELEMENT;
    long long idx = -1;
    st = bnd_map_find(data, len, key, key_bool, val_bool, &idx);
    if (st != SURU_BND_OK) return st;
    if (idx < 0) return SURU_BND_ERR_MAP_MISSING_KEY;
    ((long long *)storage)[2 + idx * 2 + 1] = value;
    return SURU_BND_OK;
}

int suru_bounded_map_try_remove(void *storage, long long key, int key_bool) {
    const long long *data = NULL;
    long long len = 0;
    int st = bnd_map_validate(storage, key_bool, 0, &data, &len, NULL);
    if (st != SURU_BND_OK) return st;
    if (key_bool && !bnd_coll_bool_value(key))
        return SURU_BND_ERR_INVALID_ELEMENT;
    long long idx = -1;
    /* Value Bool-ness is not known here; validate keys only. */
    for (long long i = 0; i < len; i++) {
        if (key_bool && !bnd_coll_bool_value(data[i * 2]))
            return SURU_BND_ERR_INVALID_ELEMENT;
        if (data[i * 2] == key) { idx = i; break; }
    }
    if (idx < 0) return SURU_BND_ERR_MAP_MISSING_KEY;
    long long *h = (long long *)storage;
    for (long long i = idx; i + 1 < len; i++) {
        h[2 + i * 2] = h[2 + (i + 1) * 2];
        h[2 + i * 2 + 1] = h[2 + (i + 1) * 2 + 1];
    }
    h[0] = len - 1;
    return SURU_BND_OK;
}

int suru_bounded_map_try_key_at(const void *storage, long long index,
                                long long *out) {
    const long long *data = NULL;
    long long len = 0;
    int st = bnd_map_validate(storage, 0, 0, &data, &len, NULL);
    if (st != SURU_BND_OK) return st;
    if (index < 0 || index >= len) return SURU_BND_ERR_BOUNDS;
    if (out) *out = data[index * 2];
    return SURU_BND_OK;
}

int suru_bounded_map_try_equal(const void *a, const void *b, int key_bool,
                               int val_bool, long long *out) {
    if (out) *out = 0;
    const long long *da = NULL, *db = NULL;
    long long la = 0, lb = 0;
    int st = bnd_map_validate(a, key_bool, val_bool, &da, &la, NULL);
    if (st != SURU_BND_OK) return st;
    st = bnd_map_validate(b, key_bool, val_bool, &db, &lb, NULL);
    if (st != SURU_BND_OK) return st;
    for (long long i = 0; i < la; i++) {
        st = bnd_map_check_entry(da, i, key_bool, val_bool);
        if (st != SURU_BND_OK) return st;
    }
    for (long long i = 0; i < lb; i++) {
        st = bnd_map_check_entry(db, i, key_bool, val_bool);
        if (st != SURU_BND_OK) return st;
    }
    if (la != lb) return SURU_BND_OK;
    for (long long i = 0; i < la; i++) {
        long long key = da[i * 2];
        long long val = da[i * 2 + 1];
        long long idx = -1;
        for (long long j = 0; j < lb; j++) {
            if (db[j * 2] == key) { idx = j; break; }
        }
        if (idx < 0 || db[idx * 2 + 1] != val) return SURU_BND_OK;
    }
    if (out) *out = 1;
    return SURU_BND_OK;
}

int suru_bounded_map_try_sorted_keys(const void *map, int key_bool,
                                     int val_bool, void *out,
                                     long long out_cap) {
    const long long *data = NULL;
    long long len = 0;
    int st = bnd_map_validate(map, key_bool, val_bool, &data, &len, NULL);
    if (st != SURU_BND_OK) return st;
    st = bnd_set_out_validate(out, out_cap);
    if (st != SURU_BND_OK) return st;
    for (long long i = 0; i < len; i++) {
        st = bnd_map_check_entry(data, i, key_bool, val_bool);
        if (st != SURU_BND_OK) return st;
    }
    if (len > out_cap) return SURU_BND_ERR_CAPACITY_EXHAUSTED;
    long long *h = (long long *)out;
    for (long long i = 0; i < len; i++) h[2 + i] = data[i * 2];
    for (long long i = 1; i < len; i++) {
        long long v = h[2 + i];
        long long j = i;
        while (j > 0 && h[2 + j - 1] > v) {
            h[2 + j] = h[2 + j - 1];
            j--;
        }
        h[2 + j] = v;
    }
    h[0] = len;
    h[1] = out_cap;
    return SURU_BND_OK;
}

void suru_bounded_map_init(void *storage, long long cap, int key_bool,
                           int val_bool) {
    int st = suru_bounded_map_try_init(storage, cap, key_bool, val_bool);
    if (st != SURU_BND_OK) suru_bounded_fail(st);
}

long long suru_bounded_map_len(const void *storage) {
    long long out = 0;
    int st = suru_bounded_map_try_len(storage, &out);
    if (st != SURU_BND_OK) suru_bounded_fail(st);
    return out;
}

long long suru_bounded_map_contains(const void *storage, long long key,
                                    int key_bool) {
    long long out = 0;
    int st = suru_bounded_map_try_contains(storage, key, key_bool, &out);
    if (st != SURU_BND_OK) suru_bounded_fail(st);
    return out;
}

long long suru_bounded_map_get(const void *storage, long long key,
                               int key_bool) {
    long long out = 0;
    int st = suru_bounded_map_try_get(storage, key, key_bool, &out);
    if (st != SURU_BND_OK) suru_bounded_fail(st);
    return out;
}

void suru_bounded_map_insert(void *storage, long long key, int key_bool,
                             long long value, int val_bool) {
    int st = suru_bounded_map_try_insert(storage, key, key_bool, value,
                                         val_bool);
    if (st != SURU_BND_OK) suru_bounded_fail(st);
}

void suru_bounded_map_replace(void *storage, long long key, int key_bool,
                              long long value, int val_bool) {
    int st = suru_bounded_map_try_replace(storage, key, key_bool, value,
                                          val_bool);
    if (st != SURU_BND_OK) suru_bounded_fail(st);
}

void suru_bounded_map_remove(void *storage, long long key, int key_bool) {
    int st = suru_bounded_map_try_remove(storage, key, key_bool);
    if (st != SURU_BND_OK) suru_bounded_fail(st);
}

long long suru_bounded_map_key_at(const void *storage, long long index) {
    long long out = 0;
    int st = suru_bounded_map_try_key_at(storage, index, &out);
    if (st != SURU_BND_OK) suru_bounded_fail(st);
    return out;
}

long long suru_bounded_map_equal(const void *a, const void *b, int key_bool,
                                 int val_bool) {
    long long out = 0;
    int st = suru_bounded_map_try_equal(a, b, key_bool, val_bool, &out);
    if (st != SURU_BND_OK) suru_bounded_fail(st);
    return out;
}

void suru_bounded_map_sorted_keys(const void *map, int key_bool, int val_bool,
                                  void *out, long long out_cap) {
    int st = suru_bounded_map_try_sorted_keys(map, key_bool, val_bool, out,
                                               out_cap);
    if (st != SURU_BND_OK) suru_bounded_fail(st);
}

/* ---------------- Set ---------------- */

int suru_bounded_set_try_init(void *storage, long long cap, int elem_bool) {
    if (!storage) return SURU_BND_ERR_INVALID_ACCESS;
    if (!bnd_coll_flag(elem_bool)) return SURU_BND_ERR_INVALID_ELEMENT;
    if (cap < 0 || cap > BND_COLL_MAX_CAP)
        return SURU_BND_ERR_INVALID_CAPACITY;
    long long *h = (long long *)storage;
    h[0] = 0;
    h[1] = cap;
    return SURU_BND_OK;
}

int suru_bounded_set_try_len(const void *storage, long long *out) {
    long long len = 0;
    int st = bnd_set_validate(storage, 0, NULL, &len, NULL);
    if (st != SURU_BND_OK) return st;
    if (out) *out = len;
    return SURU_BND_OK;
}

int suru_bounded_set_try_contains(const void *storage, long long value,
                                  int elem_bool, long long *out) {
    const long long *data = NULL;
    long long len = 0;
    int st = bnd_set_validate(storage, elem_bool, &data, &len, NULL);
    if (st != SURU_BND_OK) return st;
    if (elem_bool && !bnd_coll_bool_value(value))
        return SURU_BND_ERR_INVALID_ELEMENT;
    long long idx = -1;
    st = bnd_set_find(data, len, value, elem_bool, &idx);
    if (st != SURU_BND_OK) return st;
    if (out) *out = idx >= 0 ? 1 : 0;
    return SURU_BND_OK;
}

int suru_bounded_set_try_add(void *storage, long long value, int elem_bool) {
    const long long *data = NULL;
    long long len = 0, cap = 0;
    int st = bnd_set_validate(storage, elem_bool, &data, &len, &cap);
    if (st != SURU_BND_OK) return st;
    if (elem_bool && !bnd_coll_bool_value(value))
        return SURU_BND_ERR_INVALID_ELEMENT;
    long long idx = -1;
    st = bnd_set_find(data, len, value, elem_bool, &idx);
    if (st != SURU_BND_OK) return st;
    if (idx >= 0) return SURU_BND_OK;
    if (len >= cap) return SURU_BND_ERR_CAPACITY_EXHAUSTED;
    long long *h = (long long *)storage;
    h[2 + len] = value;
    h[0] = len + 1;
    return SURU_BND_OK;
}

int suru_bounded_set_try_discard(void *storage, long long value,
                                 int elem_bool) {
    const long long *data = NULL;
    long long len = 0;
    int st = bnd_set_validate(storage, elem_bool, &data, &len, NULL);
    if (st != SURU_BND_OK) return st;
    if (elem_bool && !bnd_coll_bool_value(value))
        return SURU_BND_ERR_INVALID_ELEMENT;
    long long idx = -1;
    st = bnd_set_find(data, len, value, elem_bool, &idx);
    if (st != SURU_BND_OK) return st;
    if (idx < 0) return SURU_BND_OK;
    long long *h = (long long *)storage;
    for (long long i = idx; i + 1 < len; i++) h[2 + i] = h[2 + i + 1];
    h[0] = len - 1;
    return SURU_BND_OK;
}

int suru_bounded_set_try_at(const void *storage, long long index,
                            long long *out) {
    const long long *data = NULL;
    long long len = 0;
    int st = bnd_set_validate(storage, 0, &data, &len, NULL);
    if (st != SURU_BND_OK) return st;
    if (index < 0 || index >= len) return SURU_BND_ERR_BOUNDS;
    if (out) *out = data[index];
    return SURU_BND_OK;
}

int suru_bounded_set_try_equal(const void *a, const void *b, int elem_bool,
                               long long *out) {
    if (out) *out = 0;
    const long long *da = NULL, *db = NULL;
    long long la = 0, lb = 0;
    int st = bnd_set_validate(a, elem_bool, &da, &la, NULL);
    if (st != SURU_BND_OK) return st;
    st = bnd_set_validate(b, elem_bool, &db, &lb, NULL);
    if (st != SURU_BND_OK) return st;
    for (long long i = 0; i < la; i++) {
        st = bnd_set_check_entry(da, i, elem_bool);
        if (st != SURU_BND_OK) return st;
    }
    for (long long i = 0; i < lb; i++) {
        st = bnd_set_check_entry(db, i, elem_bool);
        if (st != SURU_BND_OK) return st;
    }
    if (la != lb) return SURU_BND_OK;
    for (long long i = 0; i < la; i++) {
        int found = 0;
        for (long long j = 0; j < lb; j++)
            if (db[j] == da[i]) { found = 1; break; }
        if (!found) return SURU_BND_OK;
    }
    if (out) *out = 1;
    return SURU_BND_OK;
}

static int bnd_set_out_validate(void *out, long long out_cap) {
    if (!out) return SURU_BND_ERR_INVALID_ACCESS;
    if (out_cap < 0 || out_cap > BND_COLL_MAX_CAP)
        return SURU_BND_ERR_INVALID_CAPACITY;
    return SURU_BND_OK;
}

static int bnd_set_contains_raw(const long long *data, long long len,
                                long long v) {
    for (long long i = 0; i < len; i++)
        if (data[i] == v) return 1;
    return 0;
}

static int bnd_set_validate_all(const long long *data, long long len,
                                int elem_bool) {
    for (long long i = 0; i < len; i++) {
        int st = bnd_set_check_entry(data, i, elem_bool);
        if (st != SURU_BND_OK) return st;
    }
    return SURU_BND_OK;
}

static int bnd_set_algebra(const void *a, const void *b, int elem_bool,
                           void *out, long long out_cap, int mode) {
    const long long *da = NULL, *db = NULL;
    long long la = 0, lb = 0;
    int st = bnd_set_validate(a, elem_bool, &da, &la, NULL);
    if (st != SURU_BND_OK) return st;
    st = bnd_set_validate(b, elem_bool, &db, &lb, NULL);
    if (st != SURU_BND_OK) return st;
    st = bnd_set_out_validate(out, out_cap);
    if (st != SURU_BND_OK) return st;
    st = bnd_set_validate_all(da, la, elem_bool);
    if (st != SURU_BND_OK) return st;
    st = bnd_set_validate_all(db, lb, elem_bool);
    if (st != SURU_BND_OK) return st;
    /* First pass: count unique result elements without writing. */
    long long count = 0;
    long long tmp[2];
    (void)tmp;
    for (long long i = 0; i < la; i++) {
        int keep = 1;
        if (mode == 1 && !bnd_set_contains_raw(db, lb, da[i])) keep = 0;
        if (mode == 2 && bnd_set_contains_raw(db, lb, da[i])) keep = 0;
        if (keep) count++;
    }
    if (mode == 0) {
        for (long long i = 0; i < lb; i++) {
            if (!bnd_set_contains_raw(da, la, db[i])) count++;
        }
    }
    if (count > out_cap) return SURU_BND_ERR_CAPACITY_EXHAUSTED;
    long long *h = (long long *)out;
    h[0] = 0;
    h[1] = out_cap;
    long long n = 0;
    for (long long i = 0; i < la; i++) {
        int keep = 1;
        if (mode == 1 && !bnd_set_contains_raw(db, lb, da[i])) keep = 0;
        if (mode == 2 && bnd_set_contains_raw(db, lb, da[i])) keep = 0;
        if (keep && !bnd_set_contains_raw(h + 2, n, da[i])) {
            h[2 + n] = da[i];
            n++;
        }
    }
    if (mode == 0) {
        for (long long i = 0; i < lb; i++) {
            if (!bnd_set_contains_raw(da, la, db[i]) &&
                !bnd_set_contains_raw(h + 2, n, db[i])) {
                h[2 + n] = db[i];
                n++;
            }
        }
    }
    h[0] = n;
    return SURU_BND_OK;
}

int suru_bounded_set_try_union(const void *a, const void *b, int elem_bool,
                               void *out, long long out_cap) {
    return bnd_set_algebra(a, b, elem_bool, out, out_cap, 0);
}

int suru_bounded_set_try_intersection(const void *a, const void *b,
                                      int elem_bool, void *out,
                                      long long out_cap) {
    return bnd_set_algebra(a, b, elem_bool, out, out_cap, 1);
}

int suru_bounded_set_try_difference(const void *a, const void *b,
                                    int elem_bool, void *out,
                                    long long out_cap) {
    return bnd_set_algebra(a, b, elem_bool, out, out_cap, 2);
}

int suru_bounded_set_try_sorted(const void *set, int elem_bool, void *out,
                                long long out_cap) {
    const long long *data = NULL;
    long long len = 0;
    int st = bnd_set_validate(set, elem_bool, &data, &len, NULL);
    if (st != SURU_BND_OK) return st;
    st = bnd_set_out_validate(out, out_cap);
    if (st != SURU_BND_OK) return st;
    st = bnd_set_validate_all(data, len, elem_bool);
    if (st != SURU_BND_OK) return st;
    if (len > out_cap) return SURU_BND_ERR_CAPACITY_EXHAUSTED;
    long long *h = (long long *)out;
    for (long long i = 0; i < len; i++) h[2 + i] = data[i];
    /* Insertion sort ascending: Bool false(0) < true(1). */
    for (long long i = 1; i < len; i++) {
        long long v = h[2 + i];
        long long j = i;
        while (j > 0 && h[2 + j - 1] > v) {
            h[2 + j] = h[2 + j - 1];
            j--;
        }
        h[2 + j] = v;
    }
    h[0] = len;
    h[1] = out_cap;
    return SURU_BND_OK;
}

void suru_bounded_set_init(void *storage, long long cap, int elem_bool) {
    int st = suru_bounded_set_try_init(storage, cap, elem_bool);
    if (st != SURU_BND_OK) suru_bounded_fail(st);
}

long long suru_bounded_set_len(const void *storage) {
    long long out = 0;
    int st = suru_bounded_set_try_len(storage, &out);
    if (st != SURU_BND_OK) suru_bounded_fail(st);
    return out;
}

long long suru_bounded_set_contains(const void *storage, long long value,
                                    int elem_bool) {
    long long out = 0;
    int st = suru_bounded_set_try_contains(storage, value, elem_bool, &out);
    if (st != SURU_BND_OK) suru_bounded_fail(st);
    return out;
}

void suru_bounded_set_add(void *storage, long long value, int elem_bool) {
    int st = suru_bounded_set_try_add(storage, value, elem_bool);
    if (st != SURU_BND_OK) suru_bounded_fail(st);
}

void suru_bounded_set_discard(void *storage, long long value, int elem_bool) {
    int st = suru_bounded_set_try_discard(storage, value, elem_bool);
    if (st != SURU_BND_OK) suru_bounded_fail(st);
}

long long suru_bounded_set_at(const void *storage, long long index) {
    long long out = 0;
    int st = suru_bounded_set_try_at(storage, index, &out);
    if (st != SURU_BND_OK) suru_bounded_fail(st);
    return out;
}

long long suru_bounded_set_equal(const void *a, const void *b,
                                 int elem_bool) {
    long long out = 0;
    int st = suru_bounded_set_try_equal(a, b, elem_bool, &out);
    if (st != SURU_BND_OK) suru_bounded_fail(st);
    return out;
}

void suru_bounded_set_union(void *out, long long out_cap, int elem_bool,
                            const void *a, const void *b) {
    int st = suru_bounded_set_try_union(a, b, elem_bool, out, out_cap);
    if (st != SURU_BND_OK) suru_bounded_fail(st);
}

void suru_bounded_set_intersection(void *out, long long out_cap, int elem_bool,
                                   const void *a, const void *b) {
    int st = suru_bounded_set_try_intersection(a, b, elem_bool, out, out_cap);
    if (st != SURU_BND_OK) suru_bounded_fail(st);
}

void suru_bounded_set_difference(void *out, long long out_cap, int elem_bool,
                                 const void *a, const void *b) {
    int st = suru_bounded_set_try_difference(a, b, elem_bool, out, out_cap);
    if (st != SURU_BND_OK) suru_bounded_fail(st);
}

void suru_bounded_set_sorted(const void *set, int elem_bool, void *out,
                             long long out_cap) {
    int st = suru_bounded_set_try_sorted(set, elem_bool, out, out_cap);
    if (st != SURU_BND_OK) suru_bounded_fail(st);
}
