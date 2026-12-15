# SURU Self-Hosting Roadmap

This document records the staged migration from the C11 bootstrap compiler to a
compiler written in SURU. It is directional; a stage is complete only when its
implementation is compiled by SURU, tested, and shown equivalent to the C
component on shared fixtures.

| Stage | Component | Status in 0.7 |
|-------|-----------|---------------|
| 1 | Lexer | **Prototype complete.** `compiler/selfhost/lexer` uses sequential Text iteration and matches the C lexer's canonical output. |
| 2 | Parser | **Prototype complete.** `compiler/selfhost/parser` covers the full 0.6 grammar and matches the C parser's canonical AST records on the shared corpus. |
| 3 | Type checker / semantic analysis | Not started |
| 4 | IR construction | Not started |
| 5 | IR verification | Not started |
| 6 | Optimization | Not started |
| 7 | Backend interface | Not started |
| 8 | Compiler driver | Not started |
| 9 | Bootstrap | Not started |

## Ground rules

- C remains the bootstrap language until a SURU implementation performs the
  component's job independently.
- LLVM stays behind `compiler/src/backend/backend.c`; no LLVM type may appear in
  the SURU IR.
- A prototype must be compiled by the current compiler and tested against the C
  implementation. Source files existing is not completion.
- Implementing a lexer or parser in SURU is not self-hosting.

## Prerequisites added in 0.6

- `invoke at using text, index` for code-point access.
- `invoke gather using list-of-text` for single-allocation assembly.
- `invoke read_text using path` for source input.
- A pure lexer design that avoids mutable cross-function global collections,
  which are not reliable in 0.6 (see the final report's known limitations).

## Next step

The parser stage requires the minimum module/import subset described in
`docs/language/modules-design-0.6.md`, or a documented concatenation strategy,
before a larger SURU codebase is practical.
