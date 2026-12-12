# SURU 0.3.0 Status Report

**Date:** 2026-12-12
**Version:** 0.3.0-dev (implementation and release verification complete)
**Git tag:** `v0.3.0` **not created** (requires user approval)
**Release status:** NOT RELEASED. All development and verification gates pass; only the tag approval step remains.

## Summary

SURU 0.3.0 extends the released 0.2.0 compiler with immutable list collections,
`repeat each` iteration, and unambiguous nested invocation parsing, while
preserving the 0.1.0 and 0.2.0 baselines. Lists of Int, Text, and Bool,
`List of T` types, zero-based checked `at` indexing, `invoke length using`,
nested collection loops, and `leave`/`skip` in both loop forms are implemented
and tested end-to-end with native executables.

## Milestone status

| Milestone | Status | Evidence |
|-----------|--------|----------|
| M0 Baseline verification | DONE | 0.2.0 tree: clean build, 17/17 CTest suites; v0.1.0 and v0.2.0 tag harnesses pass; generated executables untracked and ignored |
| M1 Specification freeze | DONE | `docs/language/spec-0.3.md`, `features-0.3.md`, `docs/compiler/ir.md`, `optimizer.md`, `runtime.md`, decision record D1-D7 |
| M2 Lists | DONE | `tests/lists` (30 checks) + native e2e list cases |
| M3 Collection iteration | DONE | `repeat each`, nested loops, leave/skip native tests |
| M4 Invocation grammar | DONE | Parenthesized nesting accepted; ambiguous unparenthesized nested comma rejected; 35 function checks + e2e |
| M5 IR and verifier | DONE | 39 IR checks incl. malformed list IR, duplicate temps, use-before-def, dominance, call argument types |
| M6 Optimizer and runtime | DONE | 31 optimizer checks; `-O0`/`-O1` equivalence over stdout, stderr, exit status for every fixture |
| M7 CLI, docs, regression | DONE | CLI 19 checks; docs/examples updated; v0.1.0 and v0.2.0 baselines pass |
| M8 Release preparation | INCOMPLETE | All verification passes; annotated tag not created |

## Verification evidence (commands executed)

- Clean build: `rm -rf build && cmake -G Ninja -S . -B build && cmake --build build` -> 0 warnings, 0 errors.
- `ctest --output-on-failure` -> **18/18 test suites passed**.
- Assertion counts (all 0 failures): lexer 24, parser 65, semantic 27,
  functions 35, loops 12, IR 39, optimizer 31, e2e native 38, lists 30;
  CLI harness 19 checks; optimizer-equivalence harness passes.
- `scripts/test-v010-baseline.sh` -> v0.1.0 baseline OK (12/12 suites at tag).
- `scripts/test-v020-baseline.sh` -> v0.2.0 baseline OK (17/17 suites at tag).
- All 7 examples execute identically at `-O0` and `-O1`
  (hello, arithmetic, conditional, functions, loops, lists, iteration).
- Defined runtime bounds errors verified for positive and negative indexes:
  message on stderr with `file:line`, nonzero exit, no undefined memory access.

## Remaining work / blocker

1. **User approval to create the annotated `v0.3.0` tag** (the only blocker).
2. After tag creation, the final development report
   (`reports/SURU-0.3.0-final-development-report.md`) can replace this status
   report.

## Known limitations (documented)

- List memory is process-lifetime: the runtime allocates lists once and never
  frees them; the OS reclaims at exit (no GC/refcounting; lists immutable).
- `list{}` empty literal is rejected (no element type). Empty-list iteration
  is specified but cannot be exercised because no empty list value can be
  constructed in 0.3.
- No mutable list elements, `append`/`remove`, maps/sets, nested collections,
  collection comprehensions, generics, modules, concurrency, or self-hosting.

## Dependencies

C bootstrap compiler (C11), LLVM 21 (via `llvm-config-21`), system C compiler
and linker, libc, Linux x86-64. No new dependencies were added.

## Self-hosting

Not self-hosting. The compiler remains the C11 bootstrap implementation.

## Release checklist

| Criterion | Result |
|-----------|--------|
| 0.1.0/0.2.0 regression baselines | PASSED |
| List construction/type checking/indexing/length | PASSED |
| Collection iteration and loop control | PASSED |
| Nested invocation boundaries | PASSED |
| IR representation and verifier | PASSED |
| Optimizer correctness and -O0/-O1 equivalence | PASSED |
| Native executables compile and run | PASSED |
| CLI compatibility | PASSED |
| Documentation agrees with implementation | PASSED |
| Clean build, zero warnings | PASSED |
| Repository artifact audit | PASSED |
| `v0.3.0` tag | **NOT DONE (pending user approval)** |

## Next steps

Approve and create `v0.3.0`; then generate the final development report.
