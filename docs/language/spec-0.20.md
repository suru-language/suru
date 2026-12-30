# SURU Specification - Version 0.20

Status: release 0.20.0. Source syntax/keywords, type semantics, SIR 1, legacy
public runtime ABI 0.5 (84 symbols) and default legacy execution are
unchanged. Bounded `Map of Int to Int/Bool` and `Set of Int/Bool` are an
opt-in (`--bounded`) strict slice extension.

## 0.20 delta

- Fixed-capacity local Map/Set of primitives in strict bounded mode:
  - `Map of Int to Int`, `Map of Int to Bool`: 16-byte header `{length,
    capacity}` followed by `capacity` dense key/value pairs (two i64 each,
    insertion order); total frame bytes `16 + capacity*16`; capacity
    `max(8, literal_pair_count)` / 8 for typed empty maps, limit 1,048,576.
  - `Set of Int`, `Set of Bool`: 16-byte header followed by `capacity` i64
    elements (insertion order); total frame bytes `16 + capacity*8`; capacity
    `max(8, literal_count)` / 8 for typed empty sets, limit 1,048,576.
  - Lookup/contains/remove use dense linear scan (no hashing, no tombstones);
    `remove`/`discard` shift later entries left preserving insertion order.
- Supported operations (existing SURU grammar): `map{k to v, ...}`,
  `set{...}`, `empty Map of Int to Int|Bool`, `empty Set of Int|Bool`,
  `length`, `contains`, `get`, `insert`, `replace`, `remove`, `add`,
  `discard`, `key_at`, `at` (sets and sorted lists), `union`, `intersection`,
  `difference`, `sorted` (sets -> bounded `List of Int`/`List of Bool`),
  `repeat each` (Map keys, Set elements) with `skip`/`leave`, and structural
  `is`/`differs from` equality (unordered).
- Map contract: `insert` of an existing key traps with `duplicate map key`
  (`SURU_BND_ERR_MAP_DUPLICATE_KEY`); `get`/`replace`/`remove` of an absent
  key traps with `map key missing` (`SURU_BND_ERR_MAP_MISSING_KEY`), matching
  legacy failure classes. Map literals insert sequentially, so a duplicate
  literal key traps at run time with the duplicate-key error.
- Set contract: `add` is idempotent; `discard` of an absent element is a
  no-op; duplicates in `set{...}` collapse to one entry. `union` capacity is
  `capA + capB`, `intersection` is `min(capA, capB)`, `difference` is `capA`;
  `sorted` result capacity equals the source set capacity. Result capacity
  above 1,048,576 rejects `invalid-capacity`; frame overflow/limit rejects
  `stack-limit-exceeded`.
- Bool canonicalization: Bool keys, values and set elements must be canonical
  0/1; any other stored value rejects `invalid-element` at validation
  boundaries (`invalid-element` runtime error).
- Ownership/storage model: each Map/Set value has a single storage identity
  created by `map.make`/`set.make` (or a Set-algebra result temp) and is
  local to one function frame. Rejected: parameters (`bounded-unsupported`),
  returns (`storage-escape`), globals (`bounded-unsupported`), nesting inside
  List/Map/Set (`bounded-unsupported`), Text keys/values/elements
  (`bounded-unsupported`), and user copy/alias (`storage-escape`). The
  compiler-generated iteration snapshot (`$each_snapshot$…`) is an allowed
  read-only alias.
- Iteration mutation rule: mutating a Map/Set while it is being iterated
  (`repeat each`) rejects `storage-escape`
  (`mutation of a Map/Set during iteration is forbidden`), preserving the
  legacy snapshot semantics without aliasing bugs. Mutation after the loop
  completes is allowed.
- CFG provenance: per-state Map/Set value states carry `{identity, state}`
  (absent/present/maybe); joins merge identities and fail closed
  (`unknown-storage`) when two different live identities reach a join; stored
  snapshot slots freeze the identity until the snapshot is released.
- `map.sorted_keys` is deferred (`bounded-unsupported`); `sorted` is
  implemented for bounded Sets only.
- Allocation-free runtime `runtime/bounded/bounded_coll.{c,h}` (try + strict
  APIs for Map/Set init/len/contains/get/insert/replace/remove/key_at/equal,
  set add/discard/at/algebra/sorted); added error codes 19/20; no heap, no
  legacy runtime calls, no public ABI change.
- Both the C reference and SURU-written LLVM backends implement the subset:
  `i64[2 + cap*2]` (Map) / `i64[2 + cap]` (Set) entry-block arrays, static
  capacity inference for algebra/sorted results, bounded runtime calls, and
  no legacy retain/release or heap calls.
- 0.19 behavior preserved (List of Text, Text borrowing, scalar lists,
  globals); typed `unique` placeholders are not SURU source and nested
  Map/Set programs reject through the normal bounded collection rules.

## Not supported / deferred in bounded mode

Map/Set function parameters/returns/globals; nested Map/Set or Map/Set inside
List/Map/Set; Map/Set of Text or nested values; `map.sorted_keys`; Map/Set
copy/alias; mutation during active iteration; `Set of Bool` with non-canonical
values; dynamic capacity growth; hashed lookup; `fail_with` in bounded mode;
SIR 2. Bounded mode still requires `.suru` source and rejects SIR input.

## Scope boundaries

Implemented allocation-free slice, not a formal proof: capacity inference is
static over expression origins (`make`, algebra, load-through-slot), Map/Set
identities are single-assignment per frame, diagnostics reuse existing
bounded classes (only two runtime error codes added for distinct legacy map
failures), and no full memory-safety claim is made. See
`docs/safety/*-0.20.md`, `docs/compiler/*-0.20.md`,
`docs/runtime/*-0.20.md`, the 0.20 ADR and the final report.
