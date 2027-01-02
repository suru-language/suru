# Bounded `map.sorted_keys` - Version 0.21

Status: implemented slice in strict `--bounded` mode.

## Semantics

`invoke sorted_keys using m` on a bounded `Map of Int to Int` or
`Map of Int to Bool` produces a fresh bounded `List of Int` containing the
Map's keys in ascending order. The source Map is read-only and remains
usable; duplicate keys cannot exist in a Map. Bool values are validated but
do not affect key ordering. The result behaves as an ordinary bounded
`List of Int` for `length`, `at`, `append`, `replace`, `remove`, iteration,
equality and indexing checks.

## Capacity and frame accounting

- Result capacity equals the source Map capacity inferred by the verifier
  (`max(8, literal_pair_count)` for literals/typed empties, inferred capacity
  for load/algebra/sorted/nested sorted-keys sources).
- Frame charge: `16 + capacity*8` for the result List (existing List header
  plus capacity Int slots).
- Result identity/newness is recorded like `set.sorted`: the dest temp is a
  fresh bounded List (not an alias of the Map or another result).
- Capacity conflicts/unknowns reject `unknown-storage`; overflow above
  1,048,576 or invalid capacity rejects `invalid-capacity`; limit overflow
  rejects `stack-limit-exceeded`.

## Rejections

- Map parameters/returns/globals/nested/aliased/escaped sources keep
  `bounded-unsupported` / `storage-escape` / `unknown-storage` as before.
- Non-scalar Map types (Text keys/values, nested collections) reject
  `bounded-unsupported`.
- Source preservation: runtime validates the source header, key/value Bool
  canonicality and output capacity before writing; failure leaves source and
  output unchanged (`SURU_BND_ERR_INVALID_CAPACITY`,
  `SURU_BND_ERR_CAPACITY_EXHAUSTED`, `SURU_BND_ERR_INVALID_ELEMENT`, etc.).

## Runtime/backend

`runtime/bounded/bounded_coll.{c,h}` adds allocation-free
`suru_bounded_map_try_sorted_keys` and `suru_bounded_map_sorted_keys`
(insertion sort into caller storage, no heap, no legacy calls). C and SURU
LLVM backends allocate the result List array in the entry block and emit the
strict runtime call. No public ABI symbols or error codes are added.
