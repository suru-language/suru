# SURU Specification - Version 0.16

Status: 0.16.0 implementation complete; release tag requires explicit
approval. Source syntax/keywords, type semantics, SIR 1, legacy public runtime
ABI 0.5 (84 symbols) and default legacy execution are unchanged.

## 0.16 delta

- Fixed-capacity bounded `List of Bool` added alongside 0.15 List of Int:
  literal/empty construction, length, bounds-checked indexing, append,
  replace, remove; canonical 0/1 i64 storage validated by bounded runtime;
  same `max(8,N)` capacity/frame policy; no heap.
- Bounded static global scalar storage for Int/Bool with existing `hold`
  (immutable) / `vary` (mutable) bindings: deterministic declaration-order
  initialization in `_suru_entry` before calls/global access; direct static
  LLVM storage; no legacy runtime guards/heap; reference/collection/Text
  globals rejected.
- Provenance/lifetime/escape verification expanded for Bool lists, globals,
  branches/loops/early paths and supported scalar calls; unknown/incomplete
  provenance rejected; capacity/frame calculations checked; C/SURU verifier
  class/rejection parity and structured diagnostics; C fail-closed
  `verification-oom`, SURU structured OOM mode.
- Unified `--bounded-stack-limit=<bytes>` CLI configuration (default 1 MiB,
  same validation/limits both pipelines); invalid config rejected.
- Strict bounded path remains opt-in and free of legacy runtime/heap symbols;
  unsupported constructs rejected before emission.

## Scope boundaries

Implemented allocation-free strict subset: scalar Int/Bool code + local
fixed-capacity List of Int/Bool + static Int/Bool globals; bounded `show`
Int/Bool. Deferred/rejected: bounded Text, Map, Set, nested/List of List,
Text literals, global Text/collections, caller-region values in source,
user capacity/region syntax, SIR 2, full interprocedural borrow/lifetime
inference. Not guaranteed: formal proof, complete memory safety/security,
allocation-free operation outside implemented subset, legacy runtime safety,
elimination of C/platform/bootstrap/LLVM. See `docs/safety/*-0.16.md` and
final report.
