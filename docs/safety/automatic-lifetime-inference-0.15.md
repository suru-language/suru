# Automatic Lifetime Inference (0.15)

Status: 0.15.0 foundation/prototype; source annotations are not required or
introduced.

## Inference inputs

Compiler-internal lifetime/provenance is derived from variable scope, function
frame, control-flow joins/loops, return behavior, globals, collection
membership, region ownership side metadata, temporary lifetimes and reference
dependencies. Existing 0.14 ownership states are retained; 0.15 adds storage
provenance (legacy, static, stack, fixed-capacity, region) and capacity/frame
metadata (compiler-internal, SIR 1 unchanged).

## 0.15 implemented inference

- `--bounded` source lowering/verification assigns local fixed-capacity List
  of Int bindings stack/fixed provenance and prototype capacity from list
  literal/empty lowerings; scalar Int/Bool code has no managed storage.
- Frame bytes are summed with overflow checks and compared to the bounded
  stack budget; local list escapes (return, other/global slot store, call
  argument, nested/unsupported operation) are rejected with `storage-escape`/
  `bounded-unsupported`/`unknown-storage`.
- Ownership + provenance verifier runs in C and SURU pipelines; backend
  requires verified IR and optimization output is re-verified.
- Unknown/incomplete provenance fails closed rather than being accepted.

## 0.15 prototype/partial

SURU ownership modules `storage.suru`, `lifetimes.suru`, `regions.suru`,
`escapes.suru` define provenance vocabulary, frame/capacity helpers, region
usage helpers and mirror the bounded slice escape validation. Full automatic
borrow inference, arbitrary interprocedural global/lifetime flow, region
values in source functions and child/parent nested collection lifetime
analysis beyond the verified slice are deferred; fixtures/documentation cover
the implemented escape/return rules. C verifier allocation failures return
`verification-oom`; SURU fails closed non-zero (no acceptance).

## Deferred

Source-level borrow/move/lifetime syntax (not required), full alias/points-to
inference, region source-language escape analysis, full SIR 2 provenance
serialization, and formal soundness proof.
