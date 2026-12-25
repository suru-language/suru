# SURU Specification - Version 0.15

Status: 0.15.0 implementation complete; release tag requires explicit
approval. Source syntax/keywords, type system, module semantics, SIR 1 and
legacy public runtime ABI 0.5 (84 symbols) are unchanged.

## 0.15 delta

- Bounded-memory architecture: no general-purpose heap/GC dependency in the
  strict path; four accepted memory sources (static, bounded stack,
  fixed-capacity, caller-supplied regions); transitional legacy RC/COW
  compatibility retained.
- Compiler provenance/escape verification for a first allocation-free vertical
  slice: local fixed-capacity `List of Int` on bounded stack storage via
  `--bounded` (C `suru build/run` and SURU selfhost driver
  `--emit=llvm --bounded`); literal/empty capacity prototype
  `max(8, literal count)`; `length`/`at`/`append`/`replace`/`remove` checked;
  local list escape/return/global/nested/call rejection; no legacy allocator
  calls/linkage in strict executables.
- Bounded runtime archive (`runtime/bounded`, `runtime/platform`) malloc-free:
  fixed-capacity List of Int try/strict APIs, caller region prototype, checked
  arithmetic/alignment, allocation-free output/diagnostics, allocation guard/
  wrap probe. Separate bounded smoke tests.
- Verifier fail-closed allocation handling: C ownership/bounded verifier
  `verification-oom` with injection; SURU controlled nonzero failure.
- Legacy 0.14 runtime/ABI remains default compatibility path; bounded mode
  rejects unsupported constructs and never falls back to legacy allocator.

## Boundaries and guarantees

Implemented: bounded List of Int stack slice (C + SURU LLVM backend),
malloc-free runtime helpers/region prototype, ownership/provenance/escape
slice verification, capacity/bounds/alignment/overflow checks, allocation
audit, verifier OOM fail-closed, legacy compatibility preservation.
Prototype/deferred: static bounded source storage/Text, caller regions in
source, Maps/Sets/nested collections/Text bounded ops, full interprocedural
lifetime/borrow/region inference, SIR 2, user-facing capacity/region syntax.
Not guaranteed: formal proof, complete memory safety/security, allocation-free
operation outside the implemented slice, legacy runtime safety, elimination of
C/platform/LLVM/bootstrap dependencies. See `docs/safety/*-0.15.md` and final
report for details.
