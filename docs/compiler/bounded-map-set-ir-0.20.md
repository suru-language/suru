# Bounded Map/Set IR - Version 0.20

Status: implemented slice. IR ops and SIR 1 are unchanged; bounded Map/Set
uses the existing Map/Set ops
(`map.make`, `set.make`, `map.get`, `map.contains`, `map.insert`,
`map.replace`, `map.remove`, `map.key_at`, `set.contains`, `set.at`,
`set.add`, `set.discard`, `set.union`, `set.intersection`, `set.difference`,
`set.sorted`, `collection.len`, `collection.detach`/`release`,
`binop is/differs_from`, `load`/`store`, `repeat each` snapshot lowering).

## IR shapes

- `map.make Map of Int to V(args...)`: `dest_type` is the Map type,
  `args` are alternating key/value temps matching `Int`/`V`; the bounded
  verifier validates the shape, charges `16 + max(8,pairs)*16` frame bytes,
  and marks the dest temp fresh (`bnew`). Backends allocate
  `alloca i64 (2 + cap*2)` in the entry block, call strict
  `suru_bounded_map_init(storage, cap, key_bool, val_bool)`, then for each
  pair call strict `suru_bounded_map_insert(storage, key, key_bool, value,
  val_bool)`; the dest temp binds to the storage pointer.
- `set.make Set of T(args...)`: same pattern with `i64[2 + cap]` storage,
  `suru_bounded_set_init`, and `suru_bounded_set_add` per element in order
  (duplicates collapse, matching legacy set literal behavior).
- `set.union`/`set.intersection`/`set.difference`: operands `a`/`b` are
  bounded Set temps with statically inferred capacities; the static pass
  computes the result capacity (`capA+capB`/`min`/`capA`), charges
  `16 + out_cap*8`, and rejects `unknown-storage`/`invalid-capacity` when
  capacity cannot be established. Backends allocate the result array,
  call `suru_bounded_set_union/intersection/difference(out, out_cap,
  elem_bool, a, b)` and bind dest to the storage pointer.
- `set.sorted`: result is a bounded List of the Set's element type with
  capacity equal to the source set capacity; charge `16 + cap*8`; backends
  call `suru_bounded_set_sorted(set, elem_bool, out, out_cap)`; `list.at`
  on the result uses the existing bounded List of Int/Bool lowering.
- `map.get`/`map.contains`/`map.key_at`, `set.contains`/`set.at`: results
  are typed (`V`, `Bool`, `Int`, `T`); backends call
  `suru_bounded_map_get/contains/key_at` and
  `suru_bounded_set_contains/at` (strict wrappers, i64 returns), selecting
  `key_bool`/`elem_bool` from the static type.
- `map.insert`/`replace`/`remove`, `set.add`/`discard`: mutation records
  carry the target slot (`target`), source slot/value temps; backends call
  `suru_bounded_map_insert/replace/remove` and
  `suru_bounded_set_add/discard`.
- `collection.len` on Map/Set: `suru_bounded_map_len`/`suru_bounded_set_len`.
- `binop is/differs_from` on Map/Set: unordered equality via
  `suru_bounded_map_equal(a, b, key_bool, val_bool)` /
  `suru_bounded_set_equal(a, b, elem_bool)`; no `suru_equal_ref` or legacy
  release calls.
- `map.sorted_keys`: rejected `bounded-unsupported` in both verifiers and
  backends (deferred).
- `load`/`store`/`collection.detach`/`collection.release`/`repeat each`
  snapshot: same slot/snapshot machinery as other bounded collections; no
  copy, retain, or release occurs (release only clears verifier slot state
  and unfreezes snapshots; backends emit no call).

## Metadata

No new IR op, field, SIR record, or legacy change. Bounded Map/Set
metadata (identity state, capacity inference, frozen snapshot set) is
internal to the bounded verifiers and backends.

## Backends

C `compiler/src/backend/backend.c` and SURU
`compiler/selfhost/backend/llvm/{collections,misc,runtime_abi,functions}.suru`
implement the same lowering with `llvm_entry_arr`/entry-block alloca for
`i64[2 + cap*2]`/`i64[2 + cap]`, static capacity pre-scan, and calls to the
allocation-free `suru_bounded_map_*`/`suru_bounded_set_*` symbols. Strict
binaries link only `libsuru-bounded-runtime.a`; `opt -passes=verify`, `llc`,
native run and legacy output parity are verified at `-O0`/`-O1`. Legacy
(non-bounded) LLVM output is unchanged.

## Limits

No Map/Set params/returns/globals/nesting/Text forms; no copy; no
`map.sorted_keys`; no new IR/source syntax; bounded mode still requires
`.suru` source (SIR 1 lacks bounded metadata).
