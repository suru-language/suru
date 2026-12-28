# Text List CFG Analysis - Version 0.19

Status: implemented slice. Extends the 0.18 CFG provenance/lifetime analysis
for user-defined indexing, mutation and iteration

## State

In addition to 0.18 Text state (origins, descriptor location, iteration scope,
reused-local flag), each CFG state carries:

- `list id -> element origin union` (`lvalid/orig`) keyed by the `IR_LIST_MAKE`
  dest temp; in SURU stored as pseudo entries `#L<id>` in the per-block
  temp-origin map so the existing union/propagate machinery merges them.
- per temp/slot list value state `{id, state}` with states absent / present /
  maybe-uninitialized / unknown (`@<id>` token in SURU). Joins union origin
  entries per id; conflicting ids at a join fail closed
  `text-lifetime-conflict`; one-sided presence becomes maybe.

## Transfers

- `list.make` lists Text-element origins union (reject unknown/iter/reused
  local in strict validation); id = dest temp.
- `load`/`store` of List of Text propagate id/value state; maybe load rejects
  `text-lifetime-conflict`.
- `list.at` yields a Text state with the list's origin union (empty/unknown
  rejects `unknown-storage`); sets ITERATION scope when the list operand temp
  is defined by a load from a `$each_snapshot$…` slot (compiler iteration),
  ordinary otherwise (user `at`).
- `append`/`replace` validate element state and union its element origins
  into the list id; `remove` leaves origins (conservative); equality and
  length validate known list state.
- cleanup/release is a no-op.

## Fixpoint and validation

C `bnd_cfg_run` and SURU `bnd_b_cfg_run` now run the fixpoint in forgiving
mode (no error checks, absent states stay bottom, no sticky unknown) with cap
`n_blocks*8+32`, then run one strict validation pass over converged reachable
block states when `collect=false` (for summary collection `collect=true` only
return origins are accumulated and intrinsic return-local errors are still
reported). Non-convergence fails `text-lifetime-conflict`; allocations fail
`verification-oom`.

## Loop/cycle handling

Loop regions/unreachable predecessors follow 0.18; cyclic block detection
(block can reach itself) is computed per function to tag loop-reused local
Text constructions. Iteration snapshot detection uses the defining load's
slot name prefix `$each_snapshot`; snapshot aliases share the list id so
mutations update origins visible through the snapshot.

## Limits

Conservative origin union (no per-element table, removal/replacement never
shrink origins); list copy unsupported beyond compiler snapshot; list cannot
cross function boundaries; diagnostics reuse existing classes.
