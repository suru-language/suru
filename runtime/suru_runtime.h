#ifndef SURU_RUNTIME_H
#define SURU_RUNTIME_H

/*
 * SURU runtime interface (0.3).
 *
 * Called by generated code. Contains no LLVM types.
 * Memory: lists and their element arrays are allocated once and never
 * freed; the OS reclaims them at process exit. Lists are immutable.
 */

typedef struct SuruList SuruList;

/* Output primitives. */
void suru_show_int(long long value);
void suru_show_text(const char *value);
void suru_show_bool(int value);
void suru_show_list(const SuruList *list);

/* List construction: copies `count` elements. */
SuruList *suru_list_int(long long count, const long long *values);
SuruList *suru_list_text(long long count, const char *const *values);
SuruList *suru_list_bool(long long count, const long long *values);

/* Length of a list (runtime error if list is null). */
long long suru_list_length(const SuruList *list);

/* Checked zero-based element access. `file` may be empty; `line` may be 0.
 * Out-of-range or mismatched access is a defined runtime error: a message
 * on stderr and nonzero process exit. */
long long suru_list_at_int(const SuruList *list, long long index,
                           const char *file, long long line);
const char *suru_list_at_text(const SuruList *list, long long index,
                              const char *file, long long line);
long long suru_list_at_bool(const SuruList *list, long long index,
                            const char *file, long long line);

#endif /* SURU_RUNTIME_H */
