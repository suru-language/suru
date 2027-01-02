# Bounded `map.sorted_keys` IR and Backends - Version 0.21

Status: implemented slice. No new IR opcode, SIR record or SIR 1 change:
bounded `map.sorted_keys` uses the existing `map.sorted_keys` IR op.

## IR shape

- `dest = map.sorted_keys a`: `a` is a bounded scalar Map temp
  (`Map of Int to Int/Bool`), `dest` is a fresh bounded `List of Int` temp.
- Static pass verifies source is a supported scalar Map, infers source Map
  capacity (make, load-through-proven-identity, algebra/sorted chains),
  charges `16 + cap*8` result frame bytes, marks the dest fresh bounded List,
  and rejects `unknown-storage` / `invalid-capacity` / `stack-limit-exceeded`
  using existing classes. Source Map remains valid and unchanged.
- CFG pass validates source provenance (all alternatives present/known) and
  treats the result as a fresh bounded List identity; subsequent
  `list.at`/`length`/mutations use ordinary bounded List rules.

## Backends

- C `compiler/src/backend/backend.c` and SURU
  `compiler/selfhost/backend/llvm/{instructions,misc,runtime_abi}.suru`
  allocate `i64[2 + cap]` entry-block storage for the result List and emit
  `suru_bounded_map_sorted_keys(map_ptr, key_bool, val_bool, out_ptr,
  out_cap)` after statically inferring `cap` from the source Map.
- Legacy (non-bounded) `map.sorted_keys` lowering and output are unchanged
  (legacy runtime `suru_map_sorted_keys` path).

## Determinism and limits

Bounded LLVM output is deterministic; `opt -passes=verify`/`llc` accept it;
native runs match C backend and legacy sorted-key output. Limits: bounded
scalar Map sources only; Map params/returns/globals/nesting/Text values
remain rejected; result capacity equals source Map capacity; SIR 2/from-SIR
bounded mode remains rejected.
