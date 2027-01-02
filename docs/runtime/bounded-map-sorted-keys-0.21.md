# Bounded `map.sorted_keys` Runtime - Version 0.21

Status: implemented slice. Extends `runtime/bounded/bounded_coll.{c,h}` with
allocation-free Map sorted-keys operations; no public ABI change (84 legacy
symbols).

## API

- `int suru_bounded_map_try_sorted_keys(const void *map, int key_bool,
  int val_bool, void *out, long long out_cap)`
  - Validates the source Map header, key/value Bool canonicality of all
    entries, output header (`out_cap` in 0..1,048,576), then requires
    `len <= out_cap` (`SURU_BND_ERR_CAPACITY_EXHAUSTED` otherwise).
  - Copies source keys into `out` (List of Int layout: header `{len, cap}` at
    header+0/+1, elements at header+2) and performs ascending insertion sort
    on the copy. The source Map is unchanged; validation happens before any
    write, so a failed call preserves source and output storage.
  - Keys in `Map of Int to Int` and `Map of Int to Bool` are `i64`; Bool
    values are validated but not emitted.
- `void suru_bounded_map_sorted_keys(const void *map, int key_bool,
  int val_bool, void *out, long long out_cap)` — strict wrapper calling
  `suru_bounded_fail` with the try status.

No new error codes: failures reuse `SURU_BND_ERR_INVALID_ACCESS`,
`SURU_BND_ERR_INVALID_CAPACITY`, `SURU_BND_ERR_INVALID_ELEMENT`,
`SURU_BND_ERR_CAPACITY_EXHAUSTED`, etc. No malloc/calloc/realloc/free or
legacy runtime calls.
