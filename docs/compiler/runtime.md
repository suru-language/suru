# SURU Runtime

The runtime is a small C library (`runtime/`) linked into every compiled program. Its interface (`runtime/suru_runtime.h`, mirrored by declarations in `backend.h`) contains no LLVM types.

## Value representation (0.3)

```c
typedef enum {
    SURU_LIST_INT = 1,
    SURU_LIST_TEXT = 2,
    SURU_LIST_BOOL = 3
} SuruListKind;

typedef struct SuruList {
    SuruListKind kind;
    long long length;
    void *elements;
} SuruList;
```

- `Int` elements: `long long[]`
- `Text` elements: `const char *[]` (immutable NUL-terminated UTF-8 strings owned by the program object)
- `Bool` elements: `long long[]` (0/1; the backend truncates to `i1` where needed)

`Int` is `i64`, `Text` is an opaque pointer to a NUL-terminated global string, `Bool` is `i1`, and a list is an opaque pointer to `SuruList`.

## Memory strategy

Lists and element storage are allocated once with `malloc` and never freed; the operating system reclaims them at process exit. Lists are immutable, so sharing is safe and no GC, refcounting, mutation, or alias rules are needed. This is a documented 0.3 limitation, not a hidden ownership model.

## API

```c
SuruList *suru_list_int(long long count, const long long *values);
SuruList *suru_list_text(long long count, const char *const *values);
SuruList *suru_list_bool(long long count, const long long *values);
long long suru_list_length(const SuruList *list);
long long suru_list_at_int(const SuruList *list, long long index,
                           const char *file, long long line);
const char *suru_list_at_text(const SuruList *list, long long index,
                              const char *file, long long line);
long long suru_list_at_bool(const SuruList *list, long long index,
                            const char *file, long long line);
void suru_show_list(const SuruList *list);
```

`show` primitives (`suru_show_int`, `suru_show_text`, `suru_show_bool`) remain.

## Errors

Checked access validates that the list is non-NULL, the kind matches the requested element type, and `0 <= index < length`. On failure it prints a diagnostic naming the operation, index, and length (with `file:line` when provided) to stderr and exits nonzero. No invalid index reaches an unchecked pointer access.
