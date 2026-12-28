# Bounded List of Text Runtime - Version 0.19

Status: implemented slice. `runtime/bounded/bounded_list_text.{c,h}` compiled
into `libsuru-bounded-runtime.a`; no public ABI change (84 legacy symbols).

## Layout

```
offset 0   int64 length
offset 8   int64 capacity
offset 16  SuruBoundedText element[0]  (40 bytes, align 8)
offset 56  SuruBoundedText element[1]
...
```

Capacity limit 1,048,576 (`BND_LT_MAX_CAP` local constant); total bytes
`16 + capacity*40`. Descriptor fields are 40 bytes/align 8 (compile-time
`_Static_assert`); runtime accesses use byte offsets and `memcpy` for
alignment/aliasing safety.

## API

Try APIs return `SURU_BND_*` status and never partially mutate on failure;
strict wrappers call `suru_bounded_fail`:

- `_try_init(storage, cap, const SuruBoundedText *values, count)` — validates
  header/cap/count and every element with
  `suru_bounded_text_try_validate_full` before writing; header written last.
- `_try_len(storage, long long *out)` / strict `_len` returns i64.
- `_try_at(storage, index, SuruBoundedText *out)` — validates list, bounds,
  selected element fully, copies descriptor to `*out`; failure zeroes `*out`.
- `_try_append(storage, const SuruBoundedText *value)` — validates list/value
  fully, rejects capacity exhausted, copies descriptor and increments length
  only after validation.
- `_try_replace(storage, index, value)` — validates list, bounds, value;
  copies only after all checks.
- `_try_remove(storage, index)` — validates list/bounds, shifts descriptors,
  zeroes vacated slot, decrements length.
- `_try_equal(a, b, long long *out)` — validates both lists, fully validates
  all elements of both, compares length and element bytes (explicit byte
  length); strict `_equal` returns 0/1.

Errors reuse existing bounded codes: bounds -> `collection index out of
range`, capacity -> `fixed-capacity collection exhausted`, invalid capacity ->
`invalid capacity`, invalid access -> `invalid access`, invalid element
header -> `invalid collection element`, invalid descriptor -> `invalid text
value`, invalid UTF-8 -> `invalid UTF-8 text`. No malloc/calloc/realloc/free
or legacy runtime calls.

## Tests

`tests/bounded/test_bounded_runtime.c` (180 checks under ASan/UBSan/LSan)
covers full validation, init empty/multi with multibyte data, at, append to
exact capacity, capacity exhaustion preservation, replace/invalid replace
preservation, remove first/middle/last with vacated-slot zeroing, invalid
append/init preservation, invalid headers, equality (equal/different/empty/
different-origin view) and layout assertions. `check-bounded-memory.sh`
section 16 audited wrappers/nm and runtime failures on both pipelines.
