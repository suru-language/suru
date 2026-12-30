# Bounded Primitive Map and Set Collections - Version 0.20

Status: implemented slice. Fixed-capacity local `Map of Int to Int/Bool` and
`Set of Int/Bool` in strict `--bounded` mode with existing source syntax and
no IR/SIR change.

## Storage model

| Collection | Layout | Frame bytes | Backend array |
|---|---|---|---|
| Map of Int to V | 16-byte `{len, cap}` header + `cap` dense (key, value) i64 pairs | `16 + cap*16` | `i64[2 + cap*2]` |
| Set of Int/Bool | 16-byte `{len, cap}` header + `cap` dense i64 elements | `16 + cap*8` | `i64[2 + cap]` |

Capacity policy is `max(8, literal count)` with empty typed collections at 8
and an absolute limit of 1,048,576; exceeding the limit rejects
`invalid-capacity`, and frame overflow or exceeding `--bounded-stack-limit`
rejects `stack-limit-exceeded`. Entries are stored in insertion order
(linear scan; no hashing); `remove`/`discard` shift later entries left so
order stays deterministic and matches legacy semantics. Bool keys, values and
elements are validated as canonical 0/1 at boundaries.

## Operations

Supported: `map{...}`, `set{...}`, typed empties, `length`, `contains`,
`get`, `insert`, `replace`, `remove`, `add`, `discard`, `key_at`, `at`,
`repeat each` (Map keys, Set elements, including `skip`/`leave`), unordered
equality (`is`/`differs from`), Set `union`/`intersection`/`difference`, and
Set `sorted` (ascending Int/Bool list, capacity equal to the source set).
`map.sorted_keys` is deferred (`bounded-unsupported`).

Deterministic runtime failures: duplicate map key on `insert` or map literal
(`duplicate map key`), missing key on `get`/`replace`/`remove` (`map key
missing`), out-of-range `key_at`/`at` (`collection index out of range`),
capacity exhaustion on set/insert growth (`fixed-capacity collection
exhausted`), non-canonical Bool (`invalid collection element`). Failed
operations preserve prior contents and length (validate before write).

## Boundaries

Map/Set values are local to one function frame and single-identity:
parameters, globals, nesting inside List/Map/Set, Text keys/values/elements
and non-primitive forms reject `bounded-unsupported`; returns and user
copy/alias reject `storage-escape`; mutation during an active `repeat each`
over the same collection rejects `storage-escape`. The compiler-generated
snapshot alias (`$each_snapshot$…`) is read-only and freezes the identity
until released. Details in `map-set-ownership-0.20.md`,
`map-set-lifetimes-0.20.md`, `map-set-escape-analysis-0.20.md`,
`../compiler/bounded-map-set-ir-0.20.md`,
`../compiler/map-set-cfg-analysis-0.20.md`,
`../runtime/bounded-map-set-0.20.md` and the 0.20 ADR.
