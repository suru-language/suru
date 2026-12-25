# SURU Language, Compiler and Runtime Specification - Version 0.14

Status: 0.14.0 implementation complete; release tag requires explicit
approval. Language syntax, type system, module semantics, SIR 1, optimizer
semantics and public runtime ABI interface 0.5 (84 symbols) are unchanged.

## 1. 0.14 delta

0.14 formalizes memory safety and adds compiler-enforced ownership
verification foundations:

- Formal safe-program definition, terminology, guarantees/non-guarantees,
  ownership states/transitions, borrowing/lifetime rules and unsafe-boundary
  contracts under `docs/safety/*-0.14.md`.
- Hybrid architecture decision (reference counting + copy-on-write retained;
  static ownership verification added; no GC/arena/raw pointers/source borrow
  syntax): `docs/decisions/2026-12-24_suru-0.14-memory-safety-architecture.md`.
- C and SURU-written ownership verifiers run over existing IR operations,
  integrated into `ir_verify`/`verify_module` after existing checks and
  before/after optimization. Backends require verified IR.
- Ownership states are compiler-internal: uninitialized, owned, borrowed,
  shared, transferred, released, invalid, unknown. Function reference
  parameters are owned by the callee and reference results owned by caller;
  compiler-internal contract overlays can mark borrowed params/returns for
  fixtures/future analysis (not serialized in SIR 1).
- Runtime public entry validation strengthened (null/kind checks for Text
  operations, gather parts/join, fail_with/file_exists, prepare_mutation
  collection kind, overflow guards for sequence/map growth), plus a
  diagnostic-only live-object registry under `SURU_RUNTIME_DEBUG`.
- Shared ownership fixture corpus and C/SURU agreement harness; runtime
  stress/lifecycle tests and debug-build dead-object detection tests.

## 2. Safe-program guarantees and boundaries

Guarantees, enforcement layers, and explicitly not-yet-guaranteed items are
specified in `docs/safety/memory-safety-specification-0.14.md`. In summary:
ordinary safe source cannot access raw pointers/arithmetic; lifetime,
ownership, borrow, transfer, sharing, mutation, checked access,
initialization, destruction, failure cleanup, ABI and backend invariants are
mapped to static/dynamic/platform mechanisms in
`docs/safety/memory-safety-invariants-0.14.md`. Sanitizers/tests are evidence,
not proof; C runtime/platform and direct C API cyclic graphs remain privileged
or outside the safe value model.

## 3. Diagnostics and errors

Ownership error classes are listed in `docs/compiler/ownership-verifier-0.14.md`;
C diagnostics include location/location/state details with
`ownership-<class>:` prefix. SURU self-hosted harness records canonical
class text.

## 4. Version

`compiler/src/main.c` reports `suru 0.14.0`. Public runtime ABI remains
`runtime/suru_runtime.h` interface 0.5, 84 declarations.
