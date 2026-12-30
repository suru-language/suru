# Map/Set CFG Analysis - Version 0.20

Status: implemented slice. Extends the 0.19 CFG provenance/lifetime
analysis with single-identity Map/Set states and frozen-snapshot tracking.

## State

In addition to the 0.19 Text and List of Text state, each CFG state carries:

- per temp and slot Map/Set value state `{id, state}` with states
  absent/present/maybe (`BndCVal` `tcoll`/`scoll` in C; encoded as `@<id>`
  tokens in SURU `bnd_b_cur_ttemps`/`bnd_b_cur_tslots`, merged via
  `bnd_b_cmerge_map`). The identity id is the `map.make`/`set.make`/Set
  algebra result dest temp.
- an active-snapshot frozen set keyed by identity
  (`frozen` array indexed by temp id in C; `bnd_b_cur_frozen` map of id ->
  `"1"`/`"0"` in SURU, OR-merged by `bnd_b_fmerge`).

## Transfers

- `map.make`/`set.make`/`set.union`/`set.intersection`/`set.difference`
  set `{state=present, id=dest}` on the dest temp.
- `store` of a Map/Set requires a present source temp; storing a loaded
  identity into an ordinary local slot is a copy/alias rejected statically
  (`storage-escape`) and is not reached by the CFG for valid programs; a
  store into `$each_snapshot$…` copies the identity and marks it frozen.
- `load` copies the slot state to the dest temp; absent/maybe state rejects
  `unknown-storage` in the strict pass.
- `collection.release` clears the slot state and clears the frozen flag if
  the released slot is a snapshot carrying that identity;
  `collection.detach` is a no-op.
- Mutations (`map.insert`/`replace`/`remove`, `set.add`/`discard`) require
  present slot state (`unknown-storage`) and reject a frozen identity with
  `storage-escape` (`mutation of a Map/Set during iteration is forbidden`).
- Reads (`map.get`/`contains`/`key_at`, `set.contains`/`at`,
  `collection.len` on Map/Set) and equality require present temp state
  (`unknown-storage` in strict validation).
- Joins merge identity maps: matching present ids stay present; any side
  absent/maybe or unknown id collapses to `@` maybe state; two different
  present ids fail closed `unknown-storage`. Frozen flags are OR-merged.

## Fixpoint and validation

Both verifiers keep the 0.19 two-phase scheme: a forgiving compute-only
fixpoint (no error reporting for provisional states) followed by one strict
validation pass over the converged reachable block states. Analysis caps and
change detection include the new Map/Set maps (`bnd_b_maps_same` compares
them), and allocation failures inside the state maps fail closed
`verification-oom`.

## Limits

Single identity per collection; no copy. Mutations during iteration are
rejected rather than simulated via snapshots. Capacity is tracked statically
by the backends/static passes, not carried in the CFG state; the CFG state
validates provenance and identity only. Diagnostics reuse existing classes.
