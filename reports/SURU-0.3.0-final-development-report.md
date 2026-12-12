# SURU 0.3.0 Final Development Report

## 1. Release identity

| Item | Value |
|------|-------|
| Version | SURU 0.3.0 |
| Date | 2026-12-12 |
| Git tag | `v0.3.0` (annotated) |
| Commit | `fb849d9d48abc470f1412a70bfd5439935b0dc5b` |
| Compiler banner | `suru 0.3.0` |
| Release status | **Released** (tag points at the release commit) |

Previous releases preserved: `v0.1.0`, `v0.2.0`.

## 2. Executive summary

The 0.3 goal was to extend the released 0.2 compiler with list collections,
collection iteration, improved nested-call parsing, and reliability work,
without replacing the compiler or diluting SURU's identity.

Delivered:
- Immutable lists of Int, Text, and Bool (`list{...}`), the `List of T` type
  constructor, zero-based checked `xs at i` indexing, and the `length` built-in.
- `repeat each name in xs ... finish repeat`, including nesting and
  `leave repeat` / `skip repeat`.
- Unambiguous nested invocation rules: parenthesized nesting is accepted and
  ambiguous unparenthesized nested commas are rejected with a hint.
- Expanded SURU IR, a stricter verifier (SSA uniqueness, dominance, list and
  call types), a runtime with defined bounds errors, and `-O0`/`-O1`
  equivalence covering stdout, stderr, and exit status.
- 18/18 CTest suites green, zero build warnings, and both historical
  baselines reproducible.

## 3. Milestone completion

| Milestone | Status | Evidence |
|-----------|--------|----------|
| M0 Baseline verification | Complete | Clean 0.2 build, 17/17 suites; v0.1.0 and v0.2.0 tag harnesses pass; generated executables untracked and ignored |
| M1 Specification freeze | Complete | `spec-0.3.md`, `features-0.3.md`, IR/optimizer/runtime docs, decisions D1-D7 |
| M2 Lists | Complete | List suite (30 checks) + native e2e list cases |
| M3 Collection iteration | Complete | `repeat each` nested/control e2e cases |
| M4 Invocation grammar | Complete | Parenthesized nesting; ambiguous nested comma rejected; function suite (35 checks) |
| M5 IR and verifier | Complete | IR suite (39 checks), including malformed list IR and SSA/dominance rejections |
| M6 Optimizer and runtime | Complete | Optimizer suite (31 checks), equivalence harness, bounds-error tests |
| M7 CLI, docs, regression | Complete | CLI harness (19 checks), docs/examples, both baselines |
| M8 Release preparation | Complete | Clean build, full suite, artifact audit, tag `v0.3.0` |

## 4. Language changes

- **List literal**: `list{e1, e2, ...}`; homogeneous Int/Text/Bool; elements
  evaluated left-to-right; empty `list{}` rejected; nested lists rejected.
- **List type**: `List of Int|Text|Bool` in parameters and returns; inferred
  for bindings.
- **Indexing**: `xs at i` is a tight postfix (binds tighter than unary and
  binary operators); index must be Int; result is the element type; negative
  and out-of-range indexes are defined runtime errors.
- **Length**: `invoke length using xs` returns Int; reserved built-in.
- **Iteration**: `repeat each x in xs ... finish repeat`; collection and
  length evaluated once; immutable loop-scoped variable; nested loops;
  `skip` goes to the index-increment step; `leave` goes to loop exit.
- **Display**: `show xs` prints `list{...}` with `text{...}` escaped and
  `true`/`false` in their literal forms.
- **Nested calls**: `invoke f using (invoke g using 1, 2), 3` is valid;
  `invoke f using invoke g using 1, 2` is rejected with a parentheses hint.
- **Immutability**: list elements are immutable; `hold`/`vary` govern only
  rebinding.
- **Unchanged**: word operators and precedence, text/comment syntax, `weave`,
  top-level entry model, `choose`, return rules, `-O0` default.

## 5. Originality decisions

- `list{...}` extends SURU's existing braced-literal family (`text{...}`,
  `note{...}`) instead of importing `[...]`.
- `List of T` reuses the English `of` already present in `remainder of`.
- `xs at i` reuses SURU's `at` word, disambiguated from `at least`/`at most`
  by position.
- `repeat each` extends the existing `repeat`/`finish repeat`/`leave`/`skip`
  vocabulary instead of adding `for`/`foreach`.
- `invoke length using xs` follows SURU invocation syntax instead of adding
  a `len()`-style function or a special operator.
- Display round-trips to SURU literal syntax rather than adopting brackets.

Full rationale: `docs/decisions/2026-12-12_suru-0.3-decisions.md`.

## 6. Architecture changes

| Component | Change |
|-----------|--------|
| Lexer | `list`, `List`, `each`, `in`, `length`, `{`, `}` tokens |
| Parser | List literals, postfix indexing, `repeat each`, `List of T`, call-depth boundaries for nested arguments |
| AST | New nodes `AST_LIST_LIT`, `AST_LIST_INDEX`, `AST_EACH`; list types in the shared type vocabulary |
| Semantic analysis | List inference/homogeneity, index and length typing, iteration variable scope/type, list equality rejection |
| IR | `list.make`, `list.at`, `list.len`; source-file metadata; instruction line numbers; typed list values |
| Verifier | SSA uniqueness, dominator-based use validity, list operand/element checks, call argument types |
| Optimizer | List instructions kept conservatively; argument liveness fixed |
| LLVM backend | Element arrays in the entry block, runtime constructor/accessor calls, list display |
| Runtime | Tagged immutable `SuruList`, constructors, checked accessors, display, bounds diagnostics |
| CLI | Existing commands preserved; no new command needed |

## 7. Repository changes

From `v0.2.0` to `v0.3.0`: 39 commits, 47 files changed, 2458 insertions,
114 deletions (74 tracked files at release). Significant additions:
`docs/language/spec-0.3.md`, `features-0.3.md`, `docs/compiler/runtime.md`,
`docs/decisions/2026-12-12_suru-0.3-decisions.md`, `tests/lists/test_lists.c`,
`scripts/test-v020-baseline.sh`, `examples/lists.suru`,
`examples/iteration.suru`, `tests/programs/runtime/*`. Modified: lexer,
parser, AST, semantic analyzer, IR, verifier, optimizer, backend, runtime,
CLI, tests, README, CHANGELOG, AGENTS.md, `.gitignore`. Removed from tracking:
generated extensionless executables (source `.suru` files retained).

## 8. Build verification

Environment: Linux x86_64; CMake 4.2.3; Ninja 1.13.2; GCC 15.2.0;
LLVM 21.1.8 via `llvm-config-21`.

Commands executed:
```
rm -rf build
cmake -G Ninja -S . -B build
cmake --build build
```
Result: configure and build succeeded; **0 warnings, 0 errors**
(`-Wall -Wextra -Wpedantic`).

## 9. Test results

`ctest --output-on-failure`: **18/18 suites passed, 0 failed, 0 skipped.**

| Suite | Result |
|-------|--------|
| lexer_cases | 24 checks, 0 failures |
| parser_cases | 65 checks, 0 failures |
| semantic_cases | 27 checks, 0 failures |
| functions_cases | 35 checks, 0 failures |
| loops_cases | 12 checks, 0 failures |
| ir_cases | 39 checks, 0 failures |
| optimizer_cases | 31 checks, 0 failures |
| e2e_cases (native binaries) | 38 checks, 0 failures |
| lists_cases | 30 checks, 0 failures |
| lexer fixture smokes (5) + invalid fixtures (2) | all pass |
| opt_equivalence | all fixtures equivalent |
| cli_cases | 19 checks pass |

C assertion total: **301 checks, 0 failures**, plus 19 shell CLI checks.
Not tested: iteration over an empty list (no empty-list value can be
constructed in 0.3; semantics specified).

## 10. Native execution evidence

Built native executables and compared actual output:

| Program | Expected | Actual |
|---------|----------|--------|
| hello | `Hello, SURU!` | `Hello, SURU!` |
| arithmetic | `300`, `75`, `6` | `300`, `75`, `6` |
| conditional | `Adult` | `Adult` |
| functions | `Hello from a crafted function!`, `done` | match |
| loops | `1 2 3 4 5` | `1 2 3 4 5` |
| lists | `list{80, 90, 75, 95}`, `80`, `95`, `4`, text/bool lists | match |
| iteration | `10 20 30`, `10 30`, `10 20 20 40 30 60` | match |

Bounds error (native): `bounds.suru:2: runtime error: list index index 5 out
of range for list of length 3`, exit status 1. Negative index produces the
same defined error with `-1`.

## 11. Optimization evidence

`scripts/check-opt-equivalence.sh` builds every example, valid fixture, and
runtime-error fixture at `-O0` and `-O1`, executing each and comparing
stdout, stderr, and exit status separately. Result: **all fixtures
equivalent**. Optimizer unit tests confirm list operations are retained and
constant folding still refuses trapping division/remainder.

## 12. Regression compatibility

- `scripts/test-v010-baseline.sh`: builds `v0.1.0` in a worktree; 12/12
  suites pass.
- `scripts/test-v020-baseline.sh`: builds `v0.2.0` in a worktree; 17/17
  suites pass.
- The current tree's 0.2 behavior suites were migrated/retained and pass.

## 13. Known bugs and limitations

- Process-lifetime list allocation: memory is not reclaimed before exit.
- No empty-list literal; no mutable elements, `append`, `remove`, maps,
  sets, nested collections, or comprehensions.
- Equality on lists is rejected (deferred).
- No loop optimization, inlining, or aggressive cross-block optimization.
- Deferred per specification section 13: modules, generics, structures,
  concurrency, async, ownership, package infrastructure, debugger, LSP.

No known incorrect behavior in implemented features.

## 14. Dependency report

| Dependency | Role |
|------------|------|
| C bootstrap compiler (C11) | Compiler implementation language |
| LLVM 21 | Backend code generation |
| System C compiler/linker (`cc`) | Linking native executables |
| libc | Runtime and generated programs |
| Linux x86-64 | Target platform |

No new dependencies were introduced.

## 15. Self-hosting status

**Not self-hosting.** SURU is implemented by the C11 bootstrap compiler in
`compiler/`; the runtime is C as well. No SURU implementation of the
compiler exists in this release.

## 16. Release checklist

| Criterion | Result |
|-----------|--------|
| 0.1.0/0.2.0 regression tests pass | PASSED |
| Function parameters and arguments | PASSED |
| Function return values | PASSED |
| Loop behavior | PASSED |
| Loop-control validation | PASSED |
| IR represents new constructs | PASSED |
| Expanded verifier | PASSED |
| Optimizer correctness tests | PASSED |
| `-O0`/`-O1` equivalent behavior | PASSED |
| Native executables compile and run | PASSED |
| CLI compatibility | PASSED |
| Documentation matches implementation | PASSED |
| Clean build | PASSED |
| Release notes and limitations complete | PASSED |
| Annotated `v0.3.0` tag | PASSED |

## 17. Next-version recommendations (0.4.0)

1. Typed empty-list construction (e.g. a contextually typed literal) to make
   empty collections usable and testable.
2. Collection mutability and aliasing design: `append`, `remove`, indexed
   assignment, with an explicit ownership/memory model replacing
   process-lifetime allocation.
3. Maps and sets, then nested collections.
4. Module/import support to enable multi-file programs and a standard library.
5. Loop optimizations and inlining once the IR is stable, plus bounded memory.
6. Keep expanding negative tests and equivalence coverage for every new
   construct.
