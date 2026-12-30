# Bounded Map/Set Capacity and Storage - Version 0.20

Status: implemented slice. Fixed-capacity dense storage for bounded primitive
`Map of Int to Int/Bool` and `Set of Int/Bool`.

## Capacity policy

- `map.make`: `cap = max(8, pair_count)`; `set.make`: `cap = max(8, count)`.
- Typed empty `empty Map of ...` / `empty Set of ...`: `cap = 8`.
- Absolute limit `1,048,576`; exceeding it rejects `invalid-capacity`.
- Set algebra result capacity: `union = capA + capB` (overflow > limit is
  `invalid-capacity`), `intersection = min(capA, capB)`,
  `difference = capA`; `sorted` result equals source set capacity.
- Capacity of an operand is inferred statically by the verifiers and
  backends from the expression origin (`make`, algebra, `sorted`, or
  `load` through the identity's defining slot); if inference fails the
  program rejects `unknown-storage`. Capacity is not stored in CFG state and
  not part of verifier provenance beyond the identity.
- Runtime operations validate header invariants (`0 <= len <= cap <=
  1,048,576`) and return `SURU_BND_ERR_INVALID_CAPACITY` or
  `SURU_BND_ERR_INVALID_ACCESS` on corruption.

## Storage layout and overflow checks

Map frame bytes `16 + cap*16`, Set frame bytes `16 + cap*8`. All frame
arithmetic is checked against the 1 MiB verifier ceiling and the
`--bounded-stack-limit` value; overflow or excess rejects
`stack-limit-exceeded`. Backends allocate `i64[2 + cap*2]` (Map) or
`i64[2 + cap]` (Set) in the entry block, so arrays are frame-local and
zero-heap. `max(8, ...)` and alignment (all fields i64) ensure 8-byte
alignment of the header and entries.

## Failure behavior

- `map.insert` duplicate key -> `duplicate map key`; full capacity ->
  `fixed-capacity collection exhausted`; failure leaves map unchanged.
- `map.replace`/`map.remove`/`map.get` missing key -> `map key missing`;
  failure leaves map unchanged.
- `map.remove`/`set.discard` shift later entries left and decrement length;
  vacated tail entries are not observable because length bounds all reads.
- `set.add` duplicate is a no-op; `set.discard` absent is a no-op.
- Set algebra counts the unique result before writing and returns
  `fixed-capacity collection exhausted` if it would exceed `out_cap`, leaving
  the output untouched; `sorted` likewise checks `len > out_cap` before
  sorting and writing.
- Non-canonical Bool keys/values/elements return `invalid collection element`
  and leave storage unchanged.
