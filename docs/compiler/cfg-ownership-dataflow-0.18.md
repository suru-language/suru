# CFG Ownership Dataflow for Bounded Text - Version 0.18

Status: implemented slice. C reference engine in
`compiler/src/ir/bounded.c`; SURU mirror in
`compiler/selfhost/ownership/borrowing.suru` (added to all five manifests that
include the ownership units, before `escapes.suru`).

## Implementation shape

- C: `BndState` holds per-temp and per-slot state (`BndTState`: origin bitmask
  + descriptor location + scope tag; slot presence/maybe-uninitialized).
  `bnd_cfg_build` computes temp types, slot names and loop regions;
  `bnd_cfg_transfer` implements the transfer table; `bnd_join_state` merges
  reachable predecessors; `bnd_cfg_run` runs the fixpoint (`n_blocks * 8 + 32`
  iterations, `text-lifetime-conflict` on non-convergence).
- SURU: `borrowing.suru` uses `List of Map of Text to Text` block states with
  comma-separated origin tokens (`S`, `L`, `P<i>`, `I`, `U`), a maybe map,
  reachability/loop-region maps, and the same transfer/join/fixpoint rules;
  it calls `vfy_fail` with the same classes.

## Scope relative to 0.17

The existing static capacity/frame/UTF-8/list/global checks in `bounded.c` and
`escapes.suru` remain single static passes (frame bytes are never counted in
dataflow iterations). The ordered Text kind maps (`tkind`/`tslots`,
`bnd_tkind`/`bnd_skind`) are replaced by the CFG state. `bounded.c` reuses
`ownership.c`'s reachability/loop concepts and the 0.17 rule that unreachable
predecessors never affect joins.

## Maybe-uninitialized joins

A slot present on one reachable path and absent on another is merged as
present with a maybe flag (all-Text-slot origins unioned), rather than a join
error. A load of a maybe state rejects `text-lifetime-conflict` unless a store
overwrites it first. This accepts branch-scoped Text declarations
(`text_branch_scope`) while rejecting reads of conditionally initialized
bindings.

## OOM

`bounded.c` has the env-controlled allocation-failure shim
(`SURU_VERIFY_FAIL_ALLOC_AFTER`, wrapping `malloc`/`calloc`/`realloc`) and
checks every allocation; any failure yields `verification-oom` and never
accepts. SURU verifier OOM mode covers the new maps through the existing
allocation-failure mechanism.
