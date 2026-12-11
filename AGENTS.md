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

## Project layout

- `compiler/` - the bootstrap C (C11) compiler.
  - `include/suru/*.h` - public headers.
  - `src/lexer/` - lexer.
  - `src/parser/`, `src/ast/`, `src/semantic/`, `src/ir/`, `src/backend/`, `src/diagnostics/`, `src/source/` - to be added in later milestones.
- `tests/` - CTest suite. Unit tests under `tests/<component>/`, program fixtures under `tests/programs/{valid,invalid}/`.
- `docs/` - specification, architecture, and decision records.

## Milestone status

- M0 Foundation: done (builds, `suru version`).
- M1 Spec: `docs/language/spec-0.1.md` finalized.
- M2 Lexer: done. 24-assertion suite + 5 fixture smoke tests, all passing (`ctest`).
- M3 Parser & AST: done. 49-assertion parser suite + all valid/invalid fixtures.
- M4 Semantic Analysis: done. 21-assertion semantic suite (immutability, undefined, redeclaration, types, entry point), all passing.
- M5 Intermediate Representation: done. Text IR (`docs/compiler/ir.md`), lowering, verifier, `suru ir` dump; 21-assertion IR suite passing.
- M6 LLVM backend: done. Native executables verified end-to-end (18-check e2e suite).
- M7 Runtime: done (`runtime/suru_runtime.c`).
- M8 CLI: done (`suru check/build/run/version/tokens/ir`).
- M9 Release prep: done except git tagging (requires explicit approval). Docs
  updated: `docs/language/features-0.1.md`, `docs/compiler/architecture.md`,
  `CHANGELOG.md`, README status table; `examples/` populated; clean-build
  verified (configure + build + `ctest` all pass, zero warnings).

## Conventions

- C11, `-Wall -Wextra -Wpedantic`.
- LLVM 21 is the pinned backend version.
- When a milestone is completed, update this file and `docs/architecture/roadmap.md` if present.
- When files in this file are referenced and modified, keep them accurate.
