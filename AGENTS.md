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

- v0.1.0 / v0.2.0: released and preserved; reproducible via
  `scripts/test-v010-baseline.sh` and `scripts/test-v020-baseline.sh`.
- v0.3.0 M0 Baseline: done (17/17 0.2 suites, both historical baselines,
  generated binaries untracked, `.gitignore` corrected).
- M1 Spec: done (`docs/language/spec-0.3.md`, feature matrix, runtime/IR/
  optimizer docs, decision records).
- M2 Lists: done (`list{...}`, `List of T`, `at`, `length`, runtime).
- M3 Iteration: done (`repeat each`, nested loops, `leave`/`skip`).
- M4 Invocation grammar: done (parenthesized nesting; ambiguous unparenthesized
  nested commas rejected).
- M5 IR/verifier: done (list ops, SSA uniqueness, dominance, call arg types,
  malformed-IR tests).
- M6 Optimizer/runtime: done (`-O0`/`-O1` equivalence incl. stderr/exit).
- M7 CLI/docs/regression: done (docs, examples, v0.1/v0.2 baselines).
- M8 Release: done. Tagged `v0.3.0`; final report at
  `reports/SURU-0.3.0-final-development-report.md`.

## Conventions

- C11, `-Wall -Wextra -Wpedantic` (must stay warning-free).
- LLVM 21 pinned; LLVM usage confined to `compiler/src/backend/backend.c`.
- The IR is SURU-owned; never leak LLVM types outside the backend.
- Arithmetic semantics: add/sub/mul wrap; div/rem trap on zero divisor and
  Int64-min/-1; the optimizer must never fold trapping cases.
- When a milestone is completed, update this file, README status, CHANGELOG,
  and the feature matrix (`docs/language/features-0.2.md`).
