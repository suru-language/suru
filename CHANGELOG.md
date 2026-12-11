# Changelog

All notable changes to SURU will be documented in this file.

## [0.1.0] - Unreleased

### Added

- Repository foundation: CMake + Ninja build, LLVM 21 (via `llvm-config`) dev
  dependency, C11 compiler with strict warnings.
- Language specification (`docs/language/spec-0.1.md`) and design decisions.
- Lexer (`compiler/src/lexer/`) supporting keywords, identifiers, integers,
  `text{...}` literals (balanced braces, `\{`, `\}`, `\\` escapes, multiline),
  `note{...}` comments, newline tokens, source locations, and precise errors.
- Parser and AST (`compiler/src/parser/`, `compiler/src/ast/`) with
  recursive-descent parsing and the spec precedence table (`or` < `and` <
  equality < relational < additive < multiplicative < unary < primary),
  including multi-word operators (`divided by`, `differs from`, ...).
- Semantic analysis (`compiler/src/semantic/`) with block-scoped symbol
  tables, type checking (Int/Text/Bool), immutability enforcement for `hold`,
  undefined-identifier and redeclaration errors, function/duplicate-call
  validation, and the single-`main` entry-point rule.
- SURU-owned intermediate representation (`compiler/src/ir/`,
  `docs/compiler/ir.md`) with AST lowering, a verifier, and `suru ir` dumping.
- LLVM backend (`compiler/src/backend/`, isolated behind `backend.h`):
  verified IR → native object (Linux x86-64, PIC), then linked with the
  system C compiler.
- Minimal runtime (`runtime/suru_runtime.c`): `show` primitives for Int,
  Text, and Bool.
- CLI (`suru`): `version`, `tokens` (debug), `check`, `ir` (debug),
  `build [-o out]`, `run`.
- Test suite (`tests/`): 24 lexer assertions + 5 fixture smokes,
  49 parser assertions, 21 semantic assertions, 21 IR assertions,
  18 end-to-end checks (native build + execution + invalid-program rejection).
- Examples (`examples/`).

### Not yet implemented (by design)

- Parameters, arguments, return values, `give`.
- Loops (`repeat`).
- Typed variable annotations, modules, imports.
- Self-hosting (the compiler is still bootstrapped in C).

## [Unreleased]

- This changelog itself.
