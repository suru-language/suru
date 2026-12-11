# AGENTS.md

This file gives coding agents working context for the SURU project.

## Build

```bash
mkdir -p build && cd build && cmake -G Ninja .. && ninja
```

Run tests:

```bash
cd build && ctest --output-on-failure
```

Extra harnesses (also run by CTest):

```bash
./scripts/test-v010-baseline.sh      # builds the v0.1.0 tag and runs its suite
./scripts/check-opt-equivalence.sh   # -O0 vs -O1 over all valid fixtures
./scripts/check-cli.sh               # CLI forms and exit codes
```

## Project layout

- `compiler/` - the bootstrap C (C11) compiler.
  - `include/suru/*.h` - public headers (lexer, parser, ast, semantic, ir,
    optimizer, backend).
  - `src/lexer/`, `src/parser/`, `src/ast/`, `src/semantic/`, `src/ir/`,
    `src/optimizer/`, `src/backend/`, `src/diagnostics/`, `src/source/`.
- `runtime/` - minimal runtime linked into compiled programs.
- `tests/` - CTest suite. Unit tests under `tests/<component>/`, program
  fixtures under `tests/programs/{valid,invalid}/`.
- `docs/` - specification, architecture, optimizer, and decision records.

## Milestone status

- v0.1.0: released (tag `v0.1.0`); reproducible via
  `scripts/test-v010-baseline.sh`.
- v0.2.0 M0 Baseline: done (recorded clean build + 12/12 suites).
- M1 Spec: done (`docs/language/spec-0.2.md`, decision records D1-D7).
- M2 Functions: done (typed params, args, returns, recursion, globals).
- M3 Loops: done (`repeat while`, `leave`/`skip`, nesting).
- M4 Verifier: done (signature/arity/return/CFG checks, malformed-IR tests).
- M5 Optimizer: done (`-O0`/`-O1`, folding/propagation/DCE/const-branch/
  unreachable; -O0 vs -O1 equivalence harness).
- M6 CLI: done (`-O0`/`-O1`, `--optimized`, exit codes, CLI tests).
- M7 Docs/regression: in progress (docs updated; final full-suite run).
- M8 Release: pending tag `v0.2.0` (needs user approval).

## Conventions

- C11, `-Wall -Wextra -Wpedantic` (must stay warning-free).
- LLVM 21 pinned; LLVM usage confined to `compiler/src/backend/backend.c`.
- The IR is SURU-owned; never leak LLVM types outside the backend.
- Arithmetic semantics: add/sub/mul wrap; div/rem trap on zero divisor and
  Int64-min/-1; the optimizer must never fold trapping cases.
- When a milestone is completed, update this file, README status, CHANGELOG,
  and the feature matrix (`docs/language/features-0.2.md`).
