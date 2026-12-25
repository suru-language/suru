# Capacity and Exhaustion Semantics (0.15)

Status: 0.15.0 implemented for bounded List of Int and caller region
prototype; Text buffer exhaustion reserved/deferred; other collections legacy/
deferred.

## Canonical errors

C bounded runtime error codes (`runtime/bounded/bounded_runtime.h`) and
messages via `suru_bounded_fail`:
- `SURU_BND_ERR_CAPACITY_EXHAUSTED`: `bounded runtime: fixed-capacity collection exhausted`
- `SURU_BND_ERR_BOUNDS`: `bounded runtime: collection index out of range`
- `SURU_BND_ERR_INVALID_CAPACITY`: `bounded runtime: invalid capacity`
- `SURU_BND_ERR_CAPACITY_OVERFLOW`: `bounded runtime: capacity calculation overflow`
- `SURU_BND_ERR_INVALID_ACCESS`: `bounded runtime: invalid storage access`
- `SURU_BND_ERR_REGION_EXHAUSTED`: `bounded runtime: region exhausted`
- `SURU_BND_ERR_REGION_INVALID_ACCESS`: `bounded runtime: invalid region access`
- `SURU_BND_ERR_REGION_LIFETIME`: `bounded runtime: region lifetime violation`
- `SURU_BND_ERR_ALIGNMENT`: `bounded runtime: alignment error`
- `SURU_BND_ERR_STORAGE_ESCAPE`: `bounded runtime: storage escape violation`
- `SURU_BND_ERR_STACK_LIMIT`: `bounded runtime: stack resource limit exceeded`
- `SURU_BND_ERR_UNSUPPORTED`: `bounded runtime: unsupported bounded operation`

Compiler classes: `invalid-capacity`, `stack-limit-exceeded`,
`storage-escape`, `unknown-storage`, `bounded-unsupported`, `verification-oom`.

## Contract

- Capacity is established before use (bounded list stack buffer capacity
  `max(8, literal count)`, empty=8; caller region capacity at init).
- Every insert/replace/remove/alloc checks bounds/capacity/alignment/
  arithmetic before touching storage.
- Failed operation preserves existing values/length and caller state; try
  API returns canonical error code, strict generated wrappers call
  `suru_bounded_fail` (stderr static line, exit 1; no partial object).
- Checked arithmetic helpers `suru_bounded_checked_{add,mul,align}` reject
  overflow/invalid alignment. Compiler stack-frame accounting rejects overflow
  and frames over configured limit.
- No automatic realloc/rebuild/heap allocation on capacity exhaustion.

## Tests/results

`bounded_runtime`: exact capacity, capacity+1 append, empty/zero capacity,
corrupt/oversized cap, len>cap, negative cap, count>cap init, alignment and
overflow arithmetic, failed append preserves first/last/length, remove shift
and append after remove, region exhaustion/alignment/lifetime; all pass.
`bounded_programs`: list_capacity prints length/element at capacity then append
+1 exits 1 with capacity message and prior output intact; bounds failure exits
1 with index message; stack-limit test rejects compile with
`stack-limit-exceeded`. SURU backend capacity path matches C backend output/
failure behavior. Wrapper allocation probe confirms no heap allocation during
the strict success and failure paths.
