# SURU 0.1 — Compiler Implementation Plan

## Environment (verified)

- Repo `/home/error51/project/suru` is empty (only `.git`, `.kilo`).
- Toolchain: GCC/Clang, **LLVM 21** (`llvm-config-21`), CMake, Ninja, make, Linux x86-64.
- Pinned LLVM for development: **21** (documented in README + CMake fallback search for `llvm-config-2x`).

## Architecture summary

C11 bootstrap compiler, CMake + Ninja, LLVM 21 backend behind an isolated interface, SURU-owned text IR, CTest test framework, CLI `suru` with `check|build|run|version`.

Repo layout per master prompt §8: `bootstrap/stage0/c-bootstrap` holds the C sources under `compiler/{include,src/{source,lexer,parser,ast,semantic,ir,backend,diagnostics}}`, plus `runtime/`, `tests/{lexer,parser,semantic,compiler,programs}`, `examples/`, `docs/{language,compiler,architecture,decisions}`, `scripts/`. (To avoid duplicate trees, `bootstrap/stage0/c-bootstrap` will be a short README pointing to `compiler/` — documented as a structural decision, per §8's allowance.)

## Milestone tasks (ordered, gated)

### M0 — Foundation
1. Create directory tree, root `CMakeLists.txt` (C11, CTest, warnings `-Wall -Wextra`), `compiler/CMakeLists.txt`.
2. `FindLLVM.cmake` or CMake config discovery via `llvm-config-21`; fail with clear message if missing.
3. Minimal `suru version` executable + one smoke CTest. Docs: README, CHANGELOG, CONTRIBUTING, LICENSE (MIT), `docs/` skeletons, AGENTS.md.
4. Gate: `cmake -B build -G Ninja && cmake --build build && ctest` passes.

### M1 — Spec `docs/language/spec-0.1.md`
Define and freeze (with representative tests in same milestone):
- **Tokens**: keywords (`hold vary set craft invoke choose when otherwise finish show give repeat using to as is differs from plus minus times divided by remainder of above below at least and or not true false`), identifiers `[A-Za-z_][A-Za-z0-9_]*` (keywords win), integer literals, `text{...}`, `note{...}`, newlines are significant (statement terminators), whitespace otherwise ignored.
- **text literals**: delimited by `{...}` balanced braces; escapes `\{ \} \\`; may span lines (newline kept as `\n`); unterminated → lexical error.
- **note{...}**: comment, balanced-brace delimited, never nested, discarded by lexer.
- **Precedence** (low→high): `or` < `and` < `not` < comparisons (`is differs from above below at least at most`) < `plus minus` < `times divided by remainder of` < unary `minus` < primary. All left-associative.
- **Statements**: newline-terminated; blocks are `craft`/`choose`/`repeat` bodies ended by named `finish X`.
- **Functions**: `craft name [with param [, param]*]` … `finish craft`; zero-arg call: `invoke name using` (trailing `using` always present, even zero args — frozen decision). Typed params/returns **deferred**; 0.1 functions are untyped (values are i64 ints or text at runtime).
- **Entry point**: must be `craft main` with no parameters; exactly one per program; `suru build` errors otherwise.
- **Declarations**: `hold name as <expr>` immutable; `vary name as <expr>` mutable; `set name to <expr>` only on mutable, in-scope names. Types: integer and text in 0.1; mixed arithmetic rejected semantically.
- **Open decisions logged in `docs/decisions/`**: equality wording (`is`/`differs from` — implemented per prompt §4.4), typed signatures, `repeat` loop condition form (repeat-until-boolean; minimal, documented as provisional).
- Gate: spec complete; every §4 feature has an unambiguous rule.

### M2 — Lexer
`source/` (file read, UTF-8 passthrough) + `lexer/`: token struct with `line, col, length`; `text{`/`note{` handling with brace-depth counting; multiword operators (`divided by`, `remainder of`, `at least`, `at most`, `differs from`) matched greedily; errors like `lexer.suru:3:8: unterminated text literal`.
Gate: table-driven CTest lexer tests (valid, invalid, positions, escaping) pass.

### M3 — Parser + AST
Recursive descent, precedence climbing per M1 table. AST arena-allocated node types: Program, FnDecl, Param, VarDecl, Assign, Show, Give, Choose(when/otherwise arms), Repeat, Binary, Unary, Ident, IntLit, TextLit, Call, Return-implicit. Errors: `parse error at line L, col C: expected X, found Y`.
Gate: all valid example programs parse; invalid programs rejected with locations.

### M4 — Semantic analysis
Scoped symbol table (block scoping); checks: undefined ident, redeclaration in same scope, `set` on `hold`/undefined, type mismatch (int vs text; `is`/`differs from` same-type only; conditions must be boolean-valued expressions), call arity, entry-point rules. Types: `INT`, `TEXT`, `BOOL` (comparison result).
Gate: positive + negative semantic tests pass.

### M5 — SURU IR
Text-form IR (`docs/compiler/ir.md`): module → functions → basic blocks → instructions (`const, alloca, load, store, binop, cmp, call, show, give, branch, ret`). `ir/` module: builder + dump (`suru build --dump-ir`) + verifier (type/CFG/use-def checks) run before backend.
Gate: every construct lowers to verifiable IR; dump readable in tests.

### M6 — LLVM backend
`backend/` isolated interface (`backend_emit(SuruIRModule*) -> object file`): IR→LLVM IR via C API (`llvm-c`), `llvmc` verified, object emitted to `build/obj`, linked with `cc` + `runtime.a`. Ints are i64, text is `i8*` to runtime strings, bool i1.
Gate: `suru build examples/hello.suru && ./hello` prints correct output on Linux x86-64.

### M7 — Runtime (`runtime/`)
Small C runtime linked into every executable: `suru_init`, `suru_show_int`, `suru_show_text` (fwrite + newline), runtime trap on null text. No compiler internals leak into it.
Gate: compiled programs behave correctly without shortcuts.

### M8 — CLI
`tools/main.c` + `compiler/` front: `check` (parse+sema, exit 0/1), `build` (emit `./<name>` next to source or `-o`), `run` (build then exec), `version`. Real diagnostics with exit codes 0/1/2 (usage).
Gate: CLI end-to-end tests.

### M9 — Release prep
Full ctest suite, clean-build check, examples run, invalid-program matrix, docs/spec finalized with implemented-vs-deferred lists, release notes. **No git tag** (git mutations need explicit user approval).
Gate: all criteria of §9-M9 except tagging.

## Testing strategy
CTest unit tests per component (lexer/parser/sema/ir) driven by `.suru` fixture files + expected-output/expected-error files in `tests/`; end-to-end tests build and execute programs and diff stdout. Minimum coverage per master prompt §10.

## Risks
- LLVM C API changes: pinned to 21, isolated in `backend/`.
- Multiword operators vs identifiers: greedy longest-match at lex time, keyword table first.
- Newline-sensitive grammar: spec + tests frozen in M1 before lexer/parser work.

## Out of scope (deferred per prompt §5)
All advanced features; typed function signatures beyond minimal int/text params if chosen; self-hosting; version tag.
