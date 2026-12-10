# Contributing to SURU

Thanks for your interest in contributing to SURU.

## Workflow

1. Read the architecture doc (`docs/compiler/architecture.md`) and spec (`docs/language/spec-0.1.md`).
2. Implement one milestone at a time, building and testing after meaningful changes.
3. Add tests alongside new functionality.
4. Run `ctest` from the `build/` directory before submitting changes.

## Compatibility

- SURU is bootstrapped in C11 (temporary; later rewritten in SURU itself).
- LLVM 21 is the pinned backend for development.
- Avoid adding unnecessary dependencies.

## Coding style

- C11, `-Wall -Wextra -Wpedantic` clean.
- Small modules with clear responsibilities.
- Handle errors explicitly; never silently swallow failures.

## Language design rules

- Do not silently change SURU syntax; record decisions in `docs/decisions/`.
- Keep the specification synchronized with the implementation.
- Do not claim a feature works until a real test has passed.
