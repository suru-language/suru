# Bounded Map/Set Runtime - Version 0.20

Status: implemented slice. `runtime/bounded/bounded_coll.{c,h}` compiled into
`libsuru-bounded-runtime.a`; no public ABI change (84 legacy symbols).

## Layout

Map (`Map of Int to Int/Bool`):

```
offset 0       int64 length
offset 8       int64 capacity
offset 16      int64 key[0], int64 value[0]
offset 32      int64 key[1], int64 value[1]
...
```

Set (`Set of Int/Bool`):

```
offset 0       int64 length
offset 8       int64 capacity
offset 16      int64 element[0]
offset 24      int64 element[1]
...
```

Capacity limit 1,048,576 (`BND_COLL_MAX_CAP`); total bytes `16 + cap*16`
(Map) / `16 + cap*8` (Set). Entries are dense in insertion order; lookups
and contains are linear scans. Removal shifts later entries left. The header
is validated (`cap` in 0..limit, `0 <= len <= cap`) on every operation.

## API

Try APIs return `SURU_BND_*` status and preserve prior storage/length on
failure; strict wrappers call `suru_bounded_fail`:

Map:

- `_try_init(storage, cap, key_bool, val_bool)` — validate flags/cap, write
  `{len=0, cap}`.
- `_try_len`, `_try_contains(storage, key, key_bool, *out)`,
  `_try_get(storage, key, key_bool, *out)` (missing key ->
  `SURU_BND_ERR_MAP_MISSING_KEY`).
- `_try_insert(storage, key, key_bool, value, val_bool)` — duplicate key ->
  `SURU_BND_ERR_MAP_DUPLICATE_KEY`; full -> `SURU_BND_ERR_CAPACITY_EXHAUSTED`;
  both key and value flags checked (all stored entries' keys/values
  validated for Bool canonicality).
- `_try_replace` (missing -> `SURU_BND_ERR_MAP_MISSING_KEY`),
  `_try_remove` (missing -> missing-key error; shifts pairs left),
  `_try_key_at(storage, index, *out)` (bounds checked),
  `_try_equal(a, b, key_bool, val_bool, *out)` (unordered: validates both
  maps and all entries, compares lengths then key/value membership).

Set:

- `_try_init(storage, cap, elem_bool)`, `_try_len`,
  `_try_contains(storage, value, elem_bool, *out)`,
  `_try_add` (idempotent; full -> capacity exhausted),
  `_try_discard` (absent is a no-op; shifts elements left),
  `_try_at(storage, index, *out)` (bounds),
  `_try_equal(a, b, elem_bool, *out)` (unordered length + membership),
  `_try_union`/`_try_intersection`/`_try_difference(a, b, elem_bool, out,
  out_cap)` (count unique result first, reject `CAPACITY_EXHAUSTED` if
  count > `out_cap`, else write `{len, out_cap}` + elements in order),
  `_try_sorted(set, elem_bool, out, out_cap)` (copy then ascending insertion
  sort, `false < true`).

## Error codes

New in 0.20 (`runtime/bounded/bounded_runtime.h`):

- 19 `SURU_BND_ERR_MAP_DUPLICATE_KEY` — `bounded runtime: duplicate map key`
- 20 `SURU_BND_ERR_MAP_MISSING_KEY` — `bounded runtime: map key missing`

Reused: bounds, capacity exhausted, invalid capacity/access/element. Bool
flags or stored Bool values other than 0/1 return
`SURU_BND_ERR_INVALID_ELEMENT`. No malloc/calloc/realloc/free or legacy
runtime calls.

## Tests

`tests/bounded/test_bounded_runtime.c` (255 checks under ASan/UBSan/LSan)
covers Map/Set init, len, key_at/at, contains, get, insert/replace/remove,
add/discard, duplicate/missing key errors, capacity exhaustion, bool
validation, algebra and sorted (including failure preservation and output
capacity checks), equality (unordered, different lengths, values), and
invalid headers. Harness section 17 adds wrapper/nm audits, runtime-failure
message parity, stack boundaries and verifier OOM on both pipelines.
