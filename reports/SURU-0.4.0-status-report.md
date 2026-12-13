# SURU 0.4.0 Status Report

**Date:** 2026-12-13
**Version:** 0.4.0-dev (implementation and release verification complete)
**Git tag:** `v0.4.0` **not created** (requires explicit user approval)
**Release status:** NOT RELEASED. Every development and verification gate
passes; only tag approval remains.

## Executive summary

SURU 0.4.0 delivers the collection and memory foundation described in the
master specification: reference counting with copy-on-write value semantics,
typed empty collections, mutable lists, maps, snapshot iteration, defined
runtime errors for invalid indexes and map key misuse, and sanitizer-verified
reclamation. All historical baselines remain reproducible.

## Milestone status

| Milestone | Status | Evidence |
|-----------|--------|----------|
| M0 Baseline | DONE | clean 0.3 build, 18/18 suites, v0.1.0/v0.2.0 baselines pass |
| M1 Memory architecture | DONE | `docs/decisions/2026-12-12_memory-management.md`, `spec-0.4.md`, runtime/IR/optimizer docs |
| M2 Typed empty collections | DONE | `empty List of Int/Text/Bool`, `empty Map of K to V`; 41-check collection suite |
| M3 Memory management | DONE | refcount + COW, scope/loop/return cleanup, ASan/UBSan memory suite (30 checks) |
| M4 Mutable lists | DONE | `append`/`replace`/`remove`, vary-only targets, COW, snapshot iteration |
| M5 Maps | DONE | literal/type/display, `contains`/`get`, strict `insert`/`replace`/`remove`, FNV-1a |
| M6 Sets / nested collections | DEFERRED to 0.5.0 | approved deferral, recorded in feature matrix |
| M7 Optimization/reliability | DONE | `-O0`/`-O1` equivalence over stdout/stderr/exit incl. runtime errors |
| M8 Documentation/regression | DONE | spec/features/IR/optimizer/runtime/architecture, examples, v0.1–v0.3 baselines |
| M9 Release preparation | INCOMPLETE | all checks pass; annotated tag not created |

## Language delivered

- `empty List of Int|Text|Bool` and `empty Map of K to V`; `list{}`/`map{}`
  still rejected with guidance.
- `invoke append using xs, v`, `invoke replace using xs, i, v`,
  `invoke remove using xs, i` — `vary` targets only; `hold`, parameters, and
  temporaries rejected.
- `map{key to value, ...}`, `Map of K to V`, `invoke length using`,
  `invoke contains using m, k`, checked `invoke get using m, k`,
  `invoke insert/replace/remove using ...` with strict presence rules.
- Copy-on-write value semantics: aliases keep their value after mutation.
- `repeat each` iterates a retained snapshot; mutation inside the loop never
  changes what is visited.
- Scalar element/key/value types only (Int/Text/Bool); equality on
  collections is rejected; maps are not iterable.

## Build and test evidence (commands actually executed)

- `rm -rf build && cmake -G Ninja -S . -B build && cmake --build build`
  -> **0 warnings, 0 errors**.
- `ctest` -> **20/20 suites passed**.
- Assertion counts (0 failures): lexer 24, parser 65, semantic 27,
  functions 35, loops 12, IR 39, optimizer 31, e2e native 60, lists 30,
  collections 41, runtime memory 30. **394 C checks**, plus CLI harness
  19 checks and optimizer equivalence.
- `scripts/test-v010-baseline.sh`, `test-v020-baseline.sh`,
  `test-v030-baseline.sh` -> all OK (12/12, 17/17, 18/18 suites at tags).
- `scripts/check-opt-equivalence.sh` -> all fixtures equivalent at `-O0`/`-O1`
  (stdout, stderr, exit status), including missing-key/duplicate-key fixtures.
- All 9 examples run (hello, arithmetic, conditional, functions, loops,
  lists, iteration, mutable, maps).
- Memory suite built with `-fsanitize=address,undefined`; no sanitizer
  reports; allocation-failure injection exits nonzero; live-allocation count
  returns to 0 before shutdown.

## Memory-management summary (from the ADR)

Reference counting + copy-on-write. Loads retain; stores consume; callee
collection parameters own their references; scope/loop/return boundaries
release; mutation calls `suru_prepare_mutation` to detach shared storage.
Deterministic reclamation; no tracing GC needed while nested collections are
deferred. Allocation failure and bad access are defined runtime errors.

## Known limitations

- Nested collections and sets deferred to 0.5.0.
- Map/set iteration deferred; `repeat each` is List-only.
- Collection equality deferred; lists/maps cannot be compared with `is`.
- No mutable map/list inside `hold`; no element mutation through parameters.
- Text values are static literals; no text concatenation exists yet.
- Single-threaded reference counting (no atomics).

## Remaining step

1. **User approval to create the annotated `v0.4.0` tag.**
2. Then `reports/SURU-0.4.0-final-development-report.md` replaces this status
   report.

## Release checklist

| Criterion | Result |
|-----------|--------|
| 0.1/0.2/0.3 regression baselines | PASSED |
| Typed empty collections | PASSED |
| Mutable lists + rules | PASSED |
| Maps + lookup/mutation rules | PASSED |
| Memory/reclamation/sanitizers | PASSED |
| `-O0`/`-O1` equivalence | PASSED |
| Native execution | PASSED |
| CLI compatibility | PASSED |
| Clean build, zero warnings | PASSED |
| Docs agree with implementation | PASSED |
| `v0.4.0` tag | **NOT DONE (pending approval)** |
