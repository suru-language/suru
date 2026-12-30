# Bounded Map/Set Backend Lowering - Version 0.20

Status: implemented slice. C reference `compiler/src/backend/backend.c` and
SURU-written LLVM backend
`compiler/selfhost/backend/llvm/{collections,misc,runtime_abi,functions}.suru`
implement the same bounded Map/Set subset.

## Lowering summary

- Storage: one entry-block array per identity (`llvm_entry_arr "i64"
  (2 + cap*2)` for Map, `(2 + cap)` for Set; C `entry_array_alloca`), header
  written by strict `suru_bounded_map_init`/`suru_bounded_set_init`.
- Construction: `map.make` initializes then emits one
  `suru_bounded_map_insert(storage, key, key_bool, val_bool)` per literal
  pair in order; `set.make` initializes then one `suru_bounded_set_add` per
  element in order.
- Set algebra: static capacity computed from operand origins (same rules as
  the verifiers), result array allocated at that capacity, then
  `suru_bounded_set_union/intersection/difference(out, out_cap, elem_bool,
  a, b)`.
- `set.sorted`: result array at source-set capacity, then
  `suru_bounded_set_sorted(set, elem_bool, out, out_cap)`; subsequent
  `list.at`/`collection.len` on the result use the ordinary bounded List of
  Int/Bool lowering.
- Lookups: `suru_bounded_map_contains/get/key_at`,
  `suru_bounded_set_contains/at` (strict wrappers), with the type-derived
  `key_bool`/`val_bool`/`elem_bool` i32 flag arguments.
- Mutations: `suru_bounded_map_insert/replace/remove`,
  `suru_bounded_set_add/discard`.
- Length/equality: `suru_bounded_map_len`/`suru_bounded_set_len`,
  `suru_bounded_map_equal`/`suru_bounded_set_equal` (i64 0/1; no
  `suru_equal_ref`, no legacy retain/release).
- `map.sorted_keys`: rejected `bounded-unsupported` before emission.

## Determinism and compatibility

Emitted LLVM for bounded programs is byte-identical across runs and across
the C-seeded and SURU-written backends for the checked fixtures; `opt
-passes=verify` and `llc` accept it; native runs match the C backend and the
legacy compiler output at `-O0`/`-O1` (harness section 17). Strict binaries
link only `libsuru-bounded-runtime.a` and contain no legacy Map/Set symbols.
Legacy (non-bounded) LLVM output is unchanged.
