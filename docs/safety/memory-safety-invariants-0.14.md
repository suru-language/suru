# SURU Memory-Safety Invariants (0.14)

Status: 0.14.0. Each invariant maps to a written rule, an enforcement
mechanism, and evidence. Evidence is not a universal proof.

1. **Valid lifetime** — Access only while live. Static: state checks in C/SURU
   ownership verifier. Dynamic: debug lifecycle registry. Evidence:
   use-after-release fixture; `runtime_safety`.
2. **Ownership accounting** — every owned reference has a transition and
   destruction responsibility. Static: load/store/detach/release/call/ret
   rules; cleanup at exits. Dynamic: refcount release/leak checks. Evidence:
   owned_transfer/collection_cow fixtures, 54-corpus verify, leak tests.
3. **Borrow protection** — borrow cannot authorize destruction/outlive use.
   Static: borrowed contract rules. Evidence: release_of_borrowed,
   mutation-of-borrowed path; limitation: contract-overlay only.
4. **Safe transfer** — no duplicate exclusive owners. Static: store/ret
   `transferred` state; use-after-transfer fixture. Dynamic: ownership
   accounting.
5. **Safe sharing** — multiple owners may share immutable representation.
   Runtime: refcounts; static: owned+shared join/lattice; test: shared/COW
   fixtures and runtime values.
6. **Safe mutation** — observable value semantics of live aliases preserved.
   Static: detach/owned mutation rule; runtime: `suru_prepare_mutation` COW;
   tests: COW alias preservation, mutation-of-shared fixture.
7. **Checked access** — collection/Text access rejects invalid positions.
   Runtime: bounds/kind checks; tests: runtime invalid indexing, stress large
   values, differential programs.
8. **Valid initialization** — only fully initialized objects visible. Static:
   load-from-uninitialized rejection; runtime: zeroed slots/constructor paths;
   tests: use-of-uninitialized path, allocation-failure tests.
9. **Safe destruction** — object destroyed per lifecycle contract. Runtime:
   switch over object kinds, child release, inline Text free; tests: leaks,
   sanitizers, shutdown; debug registry detects dead release.
10. **Failure cleanup** — failed operation exposes no partial value/unmanaged
    ownership. Runtime: `runtime_error` terminates, checked allocations and
    error-path frees; tests: allocation-failure forks.
11. **ABI correctness** — calls crossing runtime boundaries preserve types,
    lifetimes, ownership. Static/bridge: documented contracts + kind checks in
    runtime/bridge; tests: runtime differential, 84-symbol inventory.
12. **Backend correctness** — generated code preserves ownership contracts.
    Compiler: verify before/after optimization, ownership pass in C and SURU
    pipelines; tests: C/LLVM program differential, fixed-input `.ll`
    determinism, selfhost corpus.

Evidence classes: static verifier tests, runtime unit/stress tests, sanitizers
(ASan/UBSan/LSan), leak checks, failure injection, differential/results.
Unimplemented/approximated rules are listed in `memory-safety-specification-0.14.md`
§5 and the final report.
