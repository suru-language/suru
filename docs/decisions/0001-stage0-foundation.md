# 0001: Stage-0 compiler foundation

- Status: Accepted
- Date: 2026-12-10
- Milestone: 0

## Context

SURU needs a small, testable bootstrap that can evolve into a native compiler
without making the temporary implementation language or initial backend a
permanent part of the language architecture.

## Decisions

1. **C11 bootstrap.** The initial compiler is written in portable C11 with
   compiler extensions disabled. C is temporary and no self-hosting claim is
   made.
2. **Exact backend version.** Development uses LLVM 21.1.8. CMake requires that
   exact package so API changes cannot be selected silently. An upgrade requires
   a new deliberate change, documentation, and test results.
3. **Isolated LLVM C API.** Only the LLVM adapter includes LLVM headers or uses
   LLVM types. Public interfaces expose SURU-owned C11 declarations. Later SURU
   IR will remain independent of LLVM IR and APIs.
4. **CMake and CTest.** CMake 3.20+ drives target-scoped builds. CTest runs a
   small native C assertion harness and CMake process-level CLI tests, avoiding
   a third-party test framework and Python dependency.
5. **Substantive source layout.** C bootstrap sources live under `compiler/`;
   `bootstrap/stage0/c-bootstrap/` records bootstrap ownership. Empty future
   component directories are deferred until their implementations exist.
6. **Honest minimal CLI.** Only `suru version` succeeds in Milestone 0. Other
   commands fail with a usage error until their milestones implement them.

## Consequences

The project can verify its compiler executable and LLVM linkage without yet
claiming native SURU code generation. Exact version pinning makes the initial
build reproducible but requires an intentional migration for other LLVM
versions. Backend isolation adds a small adapter layer now to reduce later
backend and self-hosting migration coupling.
