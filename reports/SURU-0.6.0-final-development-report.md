# SURU 0.6.0 Final Development Report

## 1. Version, date, commit, and tag status

- Version: **0.6.0-dev** (release candidate; version flip to `0.6.0` occurs at
  approval).
- Date: **2026-12-14**.
- Commit: `2c580b9` on `main`.
- Tag: **not created.** `v0.6.0` will be annotated on the approved release
  commit. Baseline `v0.5.0` is an annotated tag at `c548488`, present locally;
  it was not rewritten.
- Repository: `/home/error51/project/suru`.

## 2. Executive summary

SURU 0.6.0 adds the release's four language/compiler capabilities and starts
self-hosting:

1. **Set algebra** — `union`, `intersection`, `difference` over sets of equal
   element type, returning new sets in deterministic order.
2. **Efficient text construction and access** — `at` (one code point),
   `gather` (`List of Text` to one allocation), and `read_text` (UTF-8 file
   input), with `List of Text` as the documented builder.
3. **Sorted views** — `sorted` for sets and `sorted_keys` for maps with a total
   `Int` < `Bool` < `Text` ordering; nested values rejected.
4. **Optimizer** — allocation-neutral folding of literal `length` and constant
   set algebra.
5. **Self-hosting** — a compiled SURU lexer whose canonical token stream is
   byte-identical to the C lexer on the differential corpus.

The self-hosted **parser was deferred** and is recorded as incomplete. Modules
are design-only. All historical releases remain reproducible.

## 3. Original objectives

- Add set union, intersection, and difference.
- Provide efficient incremental text construction with defined ownership.
- Introduce optional sorted views with a documented ordering model.
- Improve the optimizer without changing observable behavior.
- Produce a working SURU compiler component and measurable bootstrap progress.
- Audit and reconcile the 0.5.0 baseline and canonical syntax.
- Expand tests, documentation, and historical regression coverage.

## 4. Baseline audit findings

Record: `docs/decisions/2026-12-14_suru-0.5-baseline-audit.md`.

- `v0.5.0` is annotated and resolves to `c548488`; the compiler from that commit
  reports `suru 0.5.0`; the tree was clean.
- `git ls-remote origin refs/tags/v0.5.0` returned nothing at audit time: the tag
  was local only. It was not duplicated or rewritten; publishing awaits
  approval.
- The 0.5 final report used noncanonical examples (`be`, quoted strings, `#`
  comments, braces as loop bodies, `invoke at using`). They were corrected to
  the released syntax; no syntax aliases were added.
- `spec-0.5.md` used `text{caf\u{e9}}`, an invalid escape; corrected to
  `text{café}`.
- Canonical syntax was proven both ways: a canonical program compiled and ran;
  a program using `be` and brace loops was rejected at `1:15`.

## 5. Milestone completion table

| Milestone | Status |
|-----------|--------|
| M0 Baseline verification | Complete |
| M1 Set algebra | Complete |
| M2 Text construction/access | Complete |
| M3 Sorted views | Complete |
| M4 Optimizer | Complete |
| M5 Module design | Complete (design only) |
| M6 Self-hosted lexer | Complete and differential-tested |
| M7 Self-hosted parser | **Deferred** |
| M8 Self-hosting roadmap | Complete |
| M9 IR/runtime reliability | Complete |
| M10 Testing | Complete |
| M11 Documentation | Complete |
| M12 Release preparation | Prepared; tag withheld pending approval |

## 6. Final syntax and semantics

### Set algebra

```suru
hold first as set{1, 2, 3}
hold second as set{3, 4, 5}
show invoke union using first, second
show invoke intersection using first, second
show invoke difference using first, second
```

- Two `Set` operands of identical element type; result is a new set.
- Order: union keeps the first set then new second-set elements; intersection
  and difference keep the first set's surviving elements.
- Operands are unchanged.

### Text access and construction

```suru
show invoke at using text{café}, 1
vary parts as empty List of Text
invoke append using parts, text{ab}
invoke append using parts, invoke text_of using 7
show invoke gather using parts
show invoke read_text using text{examples/hello.suru}
```

- `at`: `Text`, code-point index → one-code-point `Text`; checked.
- `gather`: `List of Text` → new `Text` in one allocation; source unchanged.
- `read_text`: `Text` path → file `Text`; missing file/invalid UTF-8 trapped.

### Sorted views

```suru
hold s as set{3, 1, 2}
show invoke sorted using s
hold m as map{text{b} to 2, text{a} to 1}
show invoke sorted_keys using m
```

- `sorted` returns `List of T`; `sorted_keys` returns `List of K`.
- Order: `Int` numeric; `Bool` false before true; `Text` UTF-8 code point.
- Nested elements/keys are compile errors. Insertion order stays the default.

### Reserved words

`union`, `intersection`, `difference`, `gather`, `read_text`, `sorted`,
`sorted_keys`; `at` is also a builtin invocation name.

## 7. Set algebra implementation

- Lexer tokens and parser builtin names for the three operations.
- Semantic typing requires two sets of identical type and rejects mismatches.
- IR: `IR_SET_UNION`, `IR_SET_INTERSECTION`, `IR_SET_DIFFERENCE`; verifier
  checks operand/result types; dumper prints each.
- Backend emits `suru_set_union/intersection/difference` and releases both
  operand temps after the call.
- Runtime builds a fresh set by structural membership, retaining result
  children; operands are never mutated.

## 8. Text construction and ownership

- No mutable string type was added. Incremental construction is
  `List of Text` + `append` (with `text_of` for scalars) + `gather`.
- `suru_text_gather` computes total bytes with overflow checking, allocates
  once, copies, and hashes; the result is immutable and independent of later
  list mutation.
- `suru_text_at` decodes exactly one validated UTF-8 scalar and traps on
  negative/out-of-range indices.
- `suru_text_read_file` validates UTF-8 and traps on open/read/encoding errors.
- Completed Text values cannot be modified through any surviving reference.

## 9. Sorted collection views

- `suru_set_sorted` and `suru_map_sorted_keys` copy the values under retain,
  then `qsort` with a total comparator. Unique set elements and map keys mean
  the order is unambiguous.
- Comparator rejects mixed/unsupported kinds; the compiler rejects nested
  values before runtime.
- Map key/value pairing is preserved in the source; `sorted_keys` returns keys
  only, as designed. Sorted map values are deferred.

## 10. Optimizer changes

- `length` of literal Text/collection literals folds to `Int` when all elements
  are constant. The literal construction is retained, so allocation behavior is
  unchanged.
- Constant set algebra over literal sets folds to an equivalent `set.make`
  while retaining both operand constructions; runtime allocation count is
  unchanged.
- New ops are marked side-effecting. `-O0` remains default.
- Equivalence re-run over all fixtures, including trapping programs.

## 11. Self-hosted lexer implementation

Location: `compiler/selfhost/lexer/`.

- `token_model.suru`: complete keyword table, character predicates, token
  constructor.
- `lexer.suru`: `lex_tokens_of(source)` — one pure function handling
  identifiers/keywords, integers (leading zeros normalized to match the C
  numeric value), `text{...}` with escapes, nested `note{...}`, punctuation,
  newlines, error classes, and EOF.
- `driver.suru`: reads fixtures and prints canonical `FILE`/`TOKEN`/`ERROR`
  records.
- `scripts/build-selfhost.sh` concatenates the units and compiles them.
- `scripts/check-selfhost-lexer.sh` compares the SURU output byte-for-byte with
  `tests/selfhost/c_lexer_dump.c`.

Corpus: the example programs, all valid fixtures, the invalid program fixtures,
and dedicated fixtures for unterminated text, unexpected character, invalid
escape, and escaped/nested braces. Result: **byte-identical** token streams,
positions, and error classes, with no runtime diagnostics from the prototype.

## 12. Self-hosted parser implementation

**Not implemented.** The parser was deferred rather than claimed. Blocking
issues found while building the lexer:

- Top-level mutable collection globals are not reliably shared across function
  bodies: each function receives a fresh stack slot for the global name.
- Mutable scalar globals also produced incorrect values across calls in a
  reduced reproduction.
- A single-function parser large enough for the full grammar is not yet
  practical without modules or smarter temporary storage.

The lexer avoids the issue by being pure. The parser is scheduled after the
relevant runtime/driver fix and the module subset. See section 23.

## 13. Module and import status

Design only: `docs/language/modules-design-0.6.md`. It covers module identity,
explicit `use` imports (proposed, not implemented), visibility, duplicates,
cycles, dependency order, cross-file diagnostics, and linking. Prototypes are
combined by `scripts/build-selfhost.sh`; no import syntax ships in 0.6.

## 14. IR and verifier changes

New ops: `IR_SET_UNION`, `IR_SET_INTERSECTION`, `IR_SET_DIFFERENCE`,
`IR_TEXT_AT`, `IR_TEXT_GATHER`, `IR_TEXT_READ`, `IR_SET_SORTED`,
`IR_MAP_SORTED_KEYS`. The verifier checks operand/result types for each; the
dumper prints them; the optimizer marks them all side-effecting. The IR remains
LLVM-independent.

## 15. Runtime changes

- `suru_set_union/intersection/difference`.
- `suru_text_at`, `suru_text_gather`, `suru_text_read_file`, plus a strict
  UTF-8 validator and sequence length decoder.
- `suru_set_sorted`, `suru_map_sorted_keys` with a total comparator.
- Live-allocation accounting and allocation-failure behavior preserved.

## 16. Repository changes

`v0.5.0..HEAD`: **45 files changed, 2291 insertions, 22 deletions** across 44
commits. New examples: `set_algebra.suru`, `text_builder.suru`,
`sorted_views.suru`. New test suite: `tests/collections/test_collections06.c`.
New harness: `tests/selfhost/`, `scripts/check-selfhost-lexer.sh`,
`scripts/build-selfhost.sh`. New docs: `spec-0.6.md`, `features-0.6.md`,
`modules-design-0.6.md`, `self-hosting-roadmap.md`, `selfhost.md`,
`2026-12-14_suru-0.6-decisions.md`, and the 0.5 baseline audit.

## 17. Exact build commands and results

```bash
cmake --build build --clean-first
ctest --test-dir build --output-on-failure
```

- Toolchain: GCC 15.2.0, CMake 4.2.3, Ninja 1.13.2, LLVM 21.1.8.
- Clean rebuild: **0 warnings, 0 errors** under `-Wall -Wextra -Wpedantic`.
- `./build/compiler/suru version` → `suru 0.6.0-dev`.

## 18. Test-suite counts and outcomes

`ctest` → **23/23 suites passed, 0 failed**.

| Suite | Result |
|-------|--------|
| lexer_cases | 24 checks |
| parser_cases | 65 checks |
| semantic_cases | 27 checks |
| functions_cases | 35 checks |
| loops_cases | 12 checks |
| ir_cases | 39 checks |
| optimizer_cases | 43 checks |
| e2e_cases | 80 checks |
| lists_cases | 30 checks |
| collections_cases | 41 checks |
| collections05_cases | 29 checks |
| collections06_cases | 29 checks |
| runtime_memory | 556 checks |
| opt_equivalence | all fixtures equivalent |
| cli_cases | 19 shell checks |
| selfhost_lexer | 2 differential checks (build+error, byte-identical output) |
| lexer fixture smokes (5) + invalid fixtures (2) | passed |

Totals: **1010 C assertions, 0 failures**, plus 21 harness checks.

## 19. Sanitizer outcomes

`tests/runtime/test_runtime_memory.c` runs under
`-fsanitize=address,undefined` with leak detection. The new set-algebra,
text-access, and sorted-view cases are covered. One test-construction defect
(passing a C string where a runtime Text pointer was required) was found and
fixed; the suite is now clean with live allocations returning to zero.

## 20. Differential compiler tests

The self-hosted lexer and the C lexer are compared byte-for-byte over the shared
corpus. Both token kinds, values, line/column positions, and error classes
match. The harness fails on any nondeterminism or diagnostic from the prototype.

## 21. `-O0` and `-O1` equivalence

`./scripts/check-opt-equivalence.sh` → all valid fixtures equivalent on stdout,
stderr, and exit status, including trapping programs. New 0.6 ops are
side-effecting and never removed.

## 22. Historical regression results

- `test-v010-baseline.sh` → OK (12/12)
- `test-v020-baseline.sh` → OK (17/17)
- `test-v030-baseline.sh` → OK (18/18)
- `test-v040-baseline.sh` → OK (20/20)
- `test-v050-baseline.sh` → OK (21/21, clean tagged worktree)

No historical tag was rewritten.

## 23. Known bugs and limitations

1. **Mutable top-level collections are not shared across functions.** Function
   bodies receive fresh stack slots for global collection names; mutation in a
   callee is lost or reads null. This blocked the parser prototype and needs a
   backend/lowering fix (real globals or a shared module state area).
2. **Mutable scalar globals across calls are unreliable** in the reduced
   reproduction; this is part of the same global-slot defect.
3. `at` on Text is O(n), making self-hosted lexing quadratic on large inputs.
4. Self-hosted parser, modules, and sorted map values are deferred.
5. Text `length` remains O(n) per call.

## 24. External dependencies

CMake, Ninja, a C11 compiler, LLVM 21 (`llvm-config-21`), and POSIX libc. No
third-party runtime libraries.

## 25. C-independence progress

The compiler remains C11. LLVM stays behind the backend. The self-hosted lexer
is the first compiled SURU compiler component and is differential-tested, but
C is still required to build and run it and no other stage has moved.

## 26. Self-hosting status

Stage 1 (lexer) prototype complete. Stage 2 (parser) deferred. Not
self-hosting; the bootstrap still requires the C compiler and runtime.

## 27. Release checklist

- [x] 0.5 baseline verified and reconciled.
- [x] Canonical syntax audited.
- [x] Set algebra implemented and tested.
- [x] Text construction with documented ownership.
- [x] Sorted views implemented and tested.
- [x] Optimizer preserves observable behavior.
- [x] Self-hosted lexer compiled and differential-tested.
- [ ] Self-hosted parser (deferred; recorded).
- [x] No-cycle invariant unchanged.
- [x] Memory-safety tests pass.
- [x] Historical baselines reproducible.
- [x] `-O0`/`-O1` equivalence passes.
- [x] All examples compile and execute (15/15).
- [x] Clean build without warnings.
- [x] Documentation matches implementation.
- [ ] Version flip to `0.6.0` and annotated `v0.6.0` tag (pending approval).

## 28. Recommendations for 0.7.0

1. Fix global storage so top-level mutable collections and scalars persist and
   are shared across calls; add regression tests.
2. Implement the self-hosted parser once globals are fixed, starting with
   bindings, expressions, and calls, then declarations and blocks.
3. Implement the minimum module/import subset or a documented unit-combination
   scheme strong enough for a multi-file SURU parser.
4. Add sorted map values or a paired ordered-entry view if demanded.
5. Consider a Text cursor/slicing primitive to remove quadratic lexing.
6. Keep the no-cycle invariant unless a separately approved memory redesign
   introduces cycles.
