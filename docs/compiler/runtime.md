# SURU Runtime

The runtime is a small C library (`runtime/`) linked into every compiled
program. Its interface (`runtime/suru_runtime.h`, mirrored by declarations in
`backend.h`) contains no LLVM types. The full memory contract is in
`docs/decisions/2026-12-12_memory-management.md`.

## Value representation (0.4)

- `Int` → `i64`; `Text` → immutable NUL-terminated UTF-8 pointer; `Bool` → `i1`.
- Collection values are opaque pointers to reference-counted objects:

```c
typedef struct SuruObject SuruObject;
typedef SuruObject SuruList;
typedef SuruObject SuruMap;

struct SuruObject {
    size_t refs;
    SuruObjectKind kind;      /* LIST or MAP */
    /* list: element kind, length, capacity, void *elements
       map:  key kind, value kind, length, entries, buckets */
};
```

Lists store Int/Bool as 64-bit slots and Text as borrowed immutable string
pointers. Maps store scalar keys/values, preserve insertion order for display,
and use FNV-1a hashing with open addressing for lookup.

## Memory strategy

Reference counting with copy-on-write. Collections are freed when their last
reference is released (scope exit, loop iteration end, argument release,
temporary release). Mutation calls `suru_prepare_mutation(&slot)` first:
shared storage is cloned, unique storage is reused. Text literal storage is
static LLVM global data and is not runtime-allocated.

## API

Output: `suru_show_int`, `suru_show_text`, `suru_show_bool`, `suru_show_list`,
`suru_show_map`.

Ownership: `suru_retain`, `suru_release`, `suru_prepare_mutation`.

Lists: `suru_list_int/text/bool` constructors, `suru_list_length`,
`suru_list_at_int/text/bool`, `suru_list_append_int/text/bool`,
`suru_list_replace_int/text/bool`, `suru_list_remove`.

Maps: `suru_map_empty`, `suru_map_insert_*`, `suru_map_replace_*`,
`suru_map_remove`, `suru_map_contains_*`, `suru_map_get_*`, `suru_map_length`.

Process: `suru_runtime_init`, `suru_runtime_shutdown`,
`suru_runtime_live_allocations`.

Testing hooks (not language API): `suru_test_alloc_fail_after(long long n)`.

## Errors

Checked access validates object kind, element type, and index/key presence.
On failure it prints a diagnostic naming the operation (plus `file:line` when
provided) to stderr and exits nonzero. Allocation overflow and allocation
failure are the same defined-error path. No invalid index or missing key
reaches unchecked memory.
