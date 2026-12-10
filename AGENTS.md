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
- M1 Spec: `docs/language/spec-0.1.md` drafted.
- M2 Lexer: implemented; unit test `lexer_hello` registered; expand coverage.
- M3-M9: pending.

## Conventions

- C11, `-Wall -Wextra -Wpedantic`.
- LLVM 21 is the pinned backend version.
- When a milestone is completed, update this file and `docs/architecture/roadmap.md` if present.
- When files in this file are referenced and modified, keep them accurate.
