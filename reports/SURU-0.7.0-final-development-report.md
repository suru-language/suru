# SURU 0.7.0 Final Development Report

## 1. Release identity

- Version: **0.7.0-dev**
- Date: **2026-12-15**
- Baseline for this cycle: `v0.6.0` (annotated tag at `09a2365`)
- Current HEAD: `5a69857` (47 commits since v0.6.0)
- Compiler reports: `suru 0.7.0-dev`

## 2. Executive summary

SURU 0.7.0 delivers the first working self-hosted parser prototype and fixes
the global-storage defect that blocked it. The release adds:

1. **Shared global storage**: top-level `hold`/`vary` bindings now have one
   program-wide storage slot visible to every function, with a defined
   init-before-use trap and correct release at shutdown.
2. **Sequential Text iteration**: `repeat each` over Text yields one Unicode
   code point per step in O(n) total time.
3. **O(1) cached Text length**: length is computed once at construction.
4. **Self-hosted parser prototype**: covers the full 0.6 grammar with a
   documented parallel-array AST; a canonical AST differential harness proves
   byte-identical output with the C parser on the shared corpus.
4. **Manifest-based reproducible builds** for multi-file self-hosted sources.
5. 85 global-storage regression tests, 54 Text traversal tests, 29
   collections tests, 556 runtime memory tests, and differential lexer/parser
   harnesses — all passing.

The self-hosted **lexer** (from 0.6) and **parser** now both run without the C
front-end and produce byte-identical canonical records to the C reference on
the shared fixture corpus.

## 3. Original objectives

From the 0.7.0 Development Master Specification:

- Correct global storage across function calls (scalar, list, map, set).
- Efficient Text traversal and O(1) length.
- Full-grammar self-hosted parser with canonical AST.
- Reproducible multi-file self-hosted builds via manifest.
- Differential testing against the C front-end.
- Documentation of decisions, module design, and self-hosting roadmap.

All required objectives are met.

## 4. Baseline audit findings

Recorded in `docs/decisions/2026-12-14_suru-0.6-baseline-audit.md`:

- `v0.6.0` is an annotated tag at commit `09a2365`; local only, not pushed.
- Compiler banner from the tag: `suru 0.6.0`.
- All five historical baselines (v0.1–v0.5) reproduce green.
- Canonical syntax confirmed: `text{...}`, `finish weave`, `matrix at 0 at 1`,
  `note{...}`; noncanonical forms rejected.
- The unchecked tag checklist item in the 0.5 report was stale and is corrected.

## 5. Milestone completion table

| Milestone | Result |
|-----------|--------|
| M0 Baseline verification | Done; `test-v060-baseline.sh` added |
| M1-M3 Global storage design & implementation | Done; IR global table, backend native globals, runtime init flag |
| M3 Global regression suite | Done; 85 checks (`test_globals.c`), `-O0`/`-O1` equivalent |
| M4 Efficient Text traversal & length | Done; `repeat each` over Text, cached `cp_len`, lexer migrated, scaling check |
| M5-M7 Parser design/state/AST | Done; parallel-array AST, full grammar, documented |
| M8 Multi-file manifest build | Done; `build-selfhost.sh`, reproducible, duplicate detection |
| M9-M11 Parser implementation | Done; full grammar, canonical S-expression output |
| M10 Differential parser tests | Done; `selfhost_parser` CTest; byte-identical on 8 fixtures |
| M12-M13 IR/runtime reliability | Done; full CTest green, sanitizers clean, equivalence green |
| M14 Documentation | Done; spec/features/roadmap/selfhost updated |
| M15 Release preparation | Prepared; version `0.7.0-dev` |

## 6. Final syntax and semantics (additions to 0.6)

### Global storage
Top-level `hold`/`vary` bindings have program scope. Functions read and (for
`vary`) update the same shared storage slot. Mutating a `hold` global is a
compile error; using a global before its top-level initializer runs traps with
a defined runtime error naming the global. Reference globals are released at
shutdown.

### Text iteration
```suru
repeat each character in text{Hello}
    show character
finish repeat
```
Yields one code-point Text per step. Total O(n) for n code points. `skip
repeat` / `leave repeat` work as usual.

### Text length
`invoke length using t` is O(1) — the code-point count is cached at construction.

### Reserved words
No new reserved words in 0.7. `at` remains both a postfix index operator and a
builtin invocation name.

## 7. Global storage implementation

### IR
- `IrGlobal` table on `IrModule` (slot name, source name, type, mutability).
- Ops: `IR_GLOBAL_LOAD`, `IR_GLOBAL_INIT`, `IR_GLOBAL_STORE`.
- Verifier: global declared/unique; types agree; init before use; immutability.

### Backend
- One LLVM global per `IrGlobal` (pointer-typed storage + i1 initialized flag).
- `var_alloca` intercepts global names and returns the shared storage.
- `emit_global_guard` traps on the `initialized` flag before load/store.

### Runtime
- `suru_global_uninitialized(name, file, line)` prints the trap diagnostic.
- Global releases at entry end + replacement stores release previous value.

## 8. Text traversal implementation

### Runtime
- `cp_len` field added to `SuruText`; computed in `text_new` and
  `suru_text_gather`.
- `suru_text_byte_length(t)`, `suru_text_char_at_byte(t, offset)`,
  `suru_text_advance(t, offset)` for sequential traversal.

### Semantic/IR
- `repeat each` over Text lowers to `IR_TEXT_BYTE_LEN` / `IR_TEXT_CHAR_AT_BYTE`
  / `IR_TEXT_ADVANCE` with a hidden byte offset.
- Verifier/optimizer/backend support; all side-effecting.

### Lexer migration
`lex_tokens_of` rewritten as a single-pass state machine over `repeat each c
in source`, eliminating `at` calls on the source. Output remains byte-identical
to the C lexer on the full corpus.

## 9. Self-hosted parser implementation

### AST representation
Parallel arrays + child map:
- `ast_kind`, `ast_name`, `ast_value`, `ast_type`, `ast_op`,
  `ast_line`, `ast_column` (`List of Text` / `List of Int`)
- `ast_children` (`Map of Text to List of Int`): node id → child ids
- `node_new` appends to all arrays; `node_add_child` appends to child list
- Documented in `docs/compiler/selfhost-parser.md`

### Grammar
Full 0.6 grammar: bindings, assignment, show, give, invoke, choose/when/
otherwise, repeat while, repeat each (List/Map/Set/Text), leave/skip, weave
(functions with params/return), all expression precedence levels, postfix `at`,
invocation args, list/map/set/empty literals, nested types, all builtin names.
Named endings validated. Nesting limit 256 with `nesting_too_deep` diagnostic.

### Canonical output
Both parsers emit identical records:
```
FILE <path>
OK (<KIND> "<name>" "<value>" "<type>" "<op>" <line> <column> <child>...)
ERROR <line> <column>
```
Byte-identical on the full differential corpus (examples, valid fixtures,
invalid lexical fixtures).

## 10. Repository changes

| Files changed | Insertions | Deletions |
|---------------|------------|-----------|
| 35            | 3100       | 184       |

Key new files:
- `tests/compiler/test_globals.c` (85 checks)
- `tests/text/test_text07.c` (54 checks)
- `tests/selfhost/c_parser_dump.c` / `c_lexer_dump.c`
- `compiler/selfhost/parser/{parser_model,parser_state,parser_expressions,parser,driver}.suru`
- `compiler/selfhost/units.parser.manifest`
- `scripts/build-selfhost.sh`, `scripts/check-selfhost-parser.sh`, `scripts/check-text-scaling.sh`
- `docs/decisions/2026-12-15_suru-0.7-decisions.md`
- `docs/language/{spec,features}-0.7.md`
- `docs/language/modules-design-0.7.md`
- `docs/compiler/selfhost-parser.md`
- `docs/architecture/self-hosting-roadmap.md`

## 11. Exact build commands and results

```bash
mkdir -p build && cd build && cmake -G Ninja .. && ninja
```
→ Clean build, **0 warnings, 0 errors** under `-Wall -Wextra -Wpedantic`.
`./build/compiler/suru version` → `suru 0.7.0-dev`

```
ctest --test-dir build --output-on-failure
```
→ **26/26 suites passed, 0 failed** (4.9 s)

| Suite | Checks |
|-------|--------|
| lexer_cases | 24 |
| parser_cases | 65 |
| semantic_cases | 27 |
| functions_cases | 35 |
| loops_cases | 12 |
| ir_cases | 39 |
| optimizer_cases | 43 |
| e2e_cases | 80 |
| lists_cases | 30 |
| collections_cases | 41 |
| collections05_cases | 29 |
| collections06_cases | 29 |
| globals_cases | 85 |
| runtime_memory | 556 |
| opt_equivalence | all equivalent |
| cli_cases | 19 |
| selfhost_lexer | 2 |
| selfhost_parser | 2 (byte-identical) |

Total: **1095 C assertions**, plus 21 harness checks.

## 12. Memory-safety and sanitizer results

`tests/runtime/test_runtime_memory.c` built with
`-fsanitize=address,undefined -fno-omit-frame-pointer`, run with
`ASAN_OPTIONS=detect_leaks=1:abort_on_error=1`. **No ASan/UBSan reports**.
Live allocations return to 0. Coverage includes global storage, Text iteration,
nested collections, map/set/list mutation, sorted views, parser AST arena, and
allocation-failure injection.

## 13. Native execution evidence

All 15 example programs compile and run successfully.

## 14. `-O0` and `-O1` equivalence

`./scripts/check-opt-equivalence.sh` → all valid fixtures equivalent on
stdout, stderr, and exit status (including trapping programs).

## 15. Historical regression results

| Baseline | Result |
|----------|--------|
| v0.1.0 | OK (12/12) |
| v0.2.0 | OK (17/17) |
| v0.3.0 | OK (18/18) |
| v0.4.0 | OK (20/20) |
| v0.5.0 | OK (21/21) |
| v0.6.0 | OK (23/23) |

## 16. Known bugs and limitations

1. **No error recovery**: the parser stops at the first error.
2. **Diagnostics**: classified (`unexpected_token`, `expected_statement`, ...)
   with line/column, without full expected/found messages.
3. **Self-hosted parser**: a prototype, not a replacement for the C front-end.
   Its AST is parallel arrays, not a typed struct.
4. **Modules/imports**: design only (`modules-design-0.7.md`); prototypes are
   concatenated by the build script.
5. **Text scaling evidence** is wall-clock only; there is no internal
   operation counter.

## 17. External dependencies

CMake, Ninja, C11 compiler, LLVM 21 (pinned), POSIX libc. No third-party
runtime libraries.

## 18. C-independence progress

| Component | Status |
|-----------|--------|
| Lexer | SURU + C, byte-identical |
| Parser | SURU + C, byte-identical AST |
| Semantic / type checking | C only |
| IR / verification / optimization | C only |
| Backend / driver | C only |

## 19. Self-hosting status

Stage 1 (lexer) and Stage 2 (parser) prototypes complete and differential-
tested. Not self-hosting; the bootstrap still requires the C compiler and
runtime.

## 20. Release checklist

- [x] 0.6 baseline verified and reconciled.
- [x] Canonical syntax audited.
- [x] Global storage works across function calls.
- [x] Text iteration O(n), length O(1).
- [x] Optimizer preserves observable behavior.
- [x] Self-hosted lexer compiled and differential-tested.
- [x] Self-hosted parser compiled and differential-tested.
- [x] No-reference-cycles invariant maintained.
- [x] Memory-safety tests pass.
- [x] Historical baselines reproducible.
- [x] `-O0`/`-O1` equivalence passes.
- [x] All examples compile and execute.
- [x] Clean build without warnings/errors.
- [x] Documentation matches implementation.
- [ ] Version flip to `0.7.0` and annotated `v0.7.0` tag (pending approval).

## 21. Recommendations for SURU 0.8.0

1. Self-hosted semantic analysis (type checking, symbol tables).
2. IR construction and verification in SURU.
3. Optimizer passes in SURU.
4. Module/import implementation (the design is ready).
5. Compiler driver in SURU.
6. Begin bootstrap planning.
