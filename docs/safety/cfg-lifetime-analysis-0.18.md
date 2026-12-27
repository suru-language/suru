# CFG Lifetime Analysis - Version 0.18

Status: implemented slice. CFG-based provenance/lifetime dataflow replaces
the ordered single-pass Text kind analysis in both bounded verifiers.

## State model

- Backing-storage origins per value: `static`, `local`, `parameter(i)`,
  plus an `unknown` sentinel. Origin sets are finite and grow monotonically.
- Descriptor location: static descriptor / frame descriptor / caller
  descriptor (documentation/precision; all known descriptor locations are
  readable within the function and returns copy to caller storage).
- Scope tag: ordinary or iteration (`ITERATION` views may not escape their
  loop scope or be returned).
- Slot presence: absent, present (with origin set/scope), or present and
  possibly uninitialized after merging a path that did not initialize it.

## Transfer functions

Literal creation -> static; `at` preserves source origins; iteration
`char_at_byte` adds the iteration tag; `join`/`text_of` Int/Bool -> local
stack; Text-source `text_of` preserves the source; load/store propagate
state; iteration-scoped store into a present non-iteration slot ->
`storage-escape`; call results substitute the callee summary; returns record
origins and reject local/iteration origins.

## CFG construction and joins

- Reachability is computed from the entry block over branch targets; only
  reachable predecessors contribute to joins.
- Blocks are processed in module order until no slot/temp state changes
  (cap `n_blocks * 8 + 32`; non-convergence fails closed
  `text-lifetime-conflict`).
- At joins, origin sets are unioned and the iteration tag is ORed. If a slot
  is present on one path and absent on another, the merged state is marked
  possibly uninitialized; a later load rejects `text-lifetime-conflict` unless
  the slot is overwritten first. This keeps out-of-scope branch-local Text
  bindings valid while rejecting use of a conditionally initialized binding.
- Loop headers/regions are derived from back edges (as in the ownership
  verifier); unreachable predecessors are excluded; optimized loops with a
  removed back edge still verify.

## Failure handling

Every allocation is checked and fails closed (`verification-oom`); injected
allocation failure at any point never accepts code. Both C and SURU implement
the same lattice, transfers, joins and class mapping; fixtures compare C/SURU
acceptance and classes at `-O0` and `-O1`.
