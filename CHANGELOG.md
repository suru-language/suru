# Changelog

All notable changes to SURU will be documented in this file.

## [0.2.0] - Unreleased

### Changed (language revision)

- **Functions**: `weave` replaces `craft`; `finish weave` ends a function.
  `craft` is rejected with a migration hint (no silent alias).
- **Entry point**: top-level executable statements are the program body,
  executed in source order. There is no source-level `main`; `main` is an
  ordinary identifier. The compiler generates a private native entry symbol.
- **Parentheses**: `(expr)` grouping implemented (0.1 spec grammar gap).
- Top-level `hold`/`vary` are module globals, readable from functions and
  settable when declared `vary`.

### Added

- Typed function parameters: `weave f taking a as Int, b as Text gives Bool`.
- Return values: `gives Int|Text|Bool` and `give <expr>`; bare `give` in
  `Nothing` functions. Return-path analysis over `choose` arms and loops.
- Invocations in expression position with comma-separated arguments
  (greedy argument rule, decision D5); forward calls, direct and mutual
  recursion.
- `repeat while <Bool> ... finish repeat` loops, `leave repeat`,
  `skip repeat` (innermost loop; invalid outside loops).
- IR: typed functions, parameter/call/return instructions, loop
  condition/body/exit blocks with back-edges, `unreachable` terminator.
- IR verifier: signature/arity/operand/return-type checks, terminator and
  CFG validation.
- Optimizer (`compiler/src/optimizer/`): constant folding (wrapping
  arithmetic; never folds trapping div/mod cases), local constant
  propagation, dead code elimination, constant branch simplification,
  unreachable block removal. `-O0` (default) and `-O1`.
- CLI: `suru build [-o out] [-O0|-O1]`, `suru run [-O0|-O1]`,
  `suru ir --optimized`; invalid options exit 2.
- Tests: function suite, loop suite, optimizer suite with -O0/-O1
  equivalence harness, CLI suite; all 0.1 suites migrated to 0.2 syntax.
- `scripts/test-v010-baseline.sh` reproduces the v0.1.0 tag and runs its
  full suite (historical regression baseline).

## [0.1.0] - 2026-12-11

- Initial release: lexer, parser/AST, semantic analysis, SURU IR + verifier,
  LLVM 21 backend, minimal runtime, CLI (`version/tokens/check/ir/build/run`),
  full test suite. Tagged `v0.1.0`.
