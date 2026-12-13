# SURU 0.4.0 Final Development Report

## 1. Release identity

| Item | Value |
|------|-------|
| Version | SURU 0.4.0 |
| Date | 2026-12-13 |
| Git tag | `v0.4.0` (annotated) |
| Commit | `a3b83590024fceabd450045762548bdf3cfb9dca` |
| Compiler banner | `suru 0.4.0` |
| Release status | **Released** (tag points at this commit) |

Preserved releases: `v0.1.0`, `v0.2.0`, `v0.3.0`.

## 2. Executive summary

SURU 0.4.0 is the collection and memory foundation release. It replaces
process-lifetime list allocation with reference counting plus copy-on-write
value semantics, adds typed empty collections, mutable lists, and maps, and
keeps every earlier baseline reproducible. All verification was executed:
clean build with zero warnings, 20/20 CTest suites, sanitizer-clean memory
tests, optimizer equivalence including defined runtime errors, and native
execution of all examples.

## 3. Original objectives

From the 0.4.0 master specification: (1) define collection ownership and
memory management; (2) typed empty-list construction; (3) safe list mutation;
(4) maps; (5) stronger collection/memory testing. Sets and nested collections
were optional and, by explicit user decision, deferred.

## 4. Milestone completion

| Milestone | Status | Evidence |
|-----------|--------|----------|
| M0 Baseline verification | Implemented | Clean 0.3 build; 18/18 suites; v0.1/v0.2 baselines pass |
| M1 Memory architecture design | Implemented | `docs/decisions/2026-12-12_memory-management.md`, `spec-0.4.md`, `features-0.4.md`, runtime/IR/optimizer docs |
| M2 Typed empty collections | Implemented | `empty List of T`, `empty Map of K to V`; collection suite 41 checks |
| M3 Memory management | Implemented | Refcount + COW; ownership lowering; memory suite 30 checks under ASan/UBSan |
| M4 Mutable lists | Implemented | `append`/`replace`/`remove`; vary-only; COW; snapshot iteration |
| M5 Maps | Implemented | `map{...}`, `Map of K to V`, `contains`/`get`, strict mutation, display |
| M6 Sets / nested collections | Deferred | Approved deferral to 0.5.0; recorded in feature matrix |
| M7 Optimization/reliability | Implemented | `-O0`/`-O1` equivalence incl. stderr/exit; side-effect-preserving optimizer |
| M8 Documentation/regression | Implemented | Docs, examples, v0.1–v0.3 baseline harnesses |
| M9 Release preparation | Implemented | Tag `v0.4.0` after all gates; this report |

## 5. Final language syntax and semantics

- **Typed empties**: `vary xs as empty List of Int`, `empty List of Text/Bool`,
  `empty Map of Text to Int` (all scalar key/value combinations). `list{}`
  and `map{}` remain compile-time errors with guidance.
- **Mutable lists** (target must be a `vary` variable):
  `invoke append using xs, v`, `invoke replace using xs, i, v`,
  `invoke remove using xs, i`.
- **Maps**: `map{k to v, ...}`, `Map of K to V` in signatures and bindings,
  `invoke length using m`, `invoke contains using m, k`,
  `invoke get using m, k` (missing key is a defined runtime error),
  `invoke insert using m, k, v` (absent required),
  `invoke replace using m, k, v` (present required),
  `invoke remove using m, k` (present required).
- **Value semantics**: assignment aliases storage, mutation clones when
  shared; `vary ys as xs` keeps `ys` unchanged after mutating `xs`.
- **Iteration**: `repeat each` retains a snapshot and captures its length
  once; mutating the source binding inside the body detaches the live binding
  and never changes what the loop visits. Maps are not iterable.
- **Display**: `list{...}` and `map{k to v, ...}` in insertion order; text is
  printed as `text{...}` with `\`, `{`, `}` escaped; empties print `list{}`
  and `map{}`.
- Unchanged: `weave`, top-level entry statements, `hold`/`vary`/`set`,
  `choose`, `give`/return-path rules, word operators and precedence,
  `text{...}`/`note{...}`, named `finish` endings, `-O0` default.
- Rejected: collection equality, nested collections, map iteration, mutation
  of `hold` bindings/parameters/temporaries, mixed element/key/value types.

## 6. Originality decisions

- `empty List of T` / `empty Map of K to V` extend the English type-constructor
  grammar instead of inventing a cast-like literal (`list of Int{}`) or a
  bracket syntax.
- Mutation stays in SURU's invocation grammar (`invoke append using ...`)
  rather than adopting method-call syntax.
- Maps use `map{key to value}` and `Map of K to V`, reusing the braced-literal
  family and the existing `of`/`to` words.
- `repeat each` keeps the snapshot rule, matching SURU's explicit, predictable
  style; no hidden live-view semantics.
- Strict map operations (insert absent / replace & remove present) make
  mistakes visible instead of silently upserting or ignoring.

## 7. Memory-management architecture and rationale

Selected: **reference counting with copy-on-write value semantics**.
Alternatives evaluated in the ADR: tracing GC (rejected for 0.4: root maps,
non-determinism, unneeded while nested collections are deferred), unique
ownership/moves (rejected: breaks existing aliasing and function passing),
regions/arenas (rejected: escape analysis/promotion complexity), hybrid
RC + trial deletion (deferred until cycles can exist), process-lifetime
allocation (rejected as permanent strategy).

Allocation: one checked allocator; overflow and OOM are defined runtime
errors. Reclamation: deterministic at scope exit, loop-iteration end,
argument release, and temporary release. Lifetime: as long as any binding,
parameter, owned temporary, or iteration snapshot references the object.
Aliasing: COW detaches before mutation. Errors: defined diagnostics with
source location. Performance: constant retain/release overhead; clone only
when shared. Migration: object header/allocator ready for collector metadata,
atomics, and refcounted text later.

## 8. Collection implementation details

- Lists store Int/Bool as 64-bit slots and Text as borrowed immutable
  pointers; geometric growth for append; shift-based remove.
- Maps store scalar keys/values, keep an insertion-order entry array for
  display, and use FNV-1a hashing with linear probing, tombstones, and
  rehash above 0.75 load; text keys compare by content.
- COW clone copies element/entry arrays and buckets; unique objects mutate
  in place.
- `suru_prepare_mutation(&slot)` always leaves the slot owning unique storage.

## 9. Compiler architecture changes

Lexer gained `map`, `Map`, `empty`, and reserved builtins (`append`,
`insert`, `remove`, `replace`, `contains`, `get`). The parser gained the map
literal/type grammar, `empty` primary, and builtin call names. The AST gained
`AST_MAP_LIT`, `AST_MAP_ENTRY`, `AST_EMPTY_COLLECTION`. Semantic analysis
gained map/list type helpers, builtins with mutation-target checks, and
collection-equality rejection. AST/headers share a flat `SuruType` covering
the nine scalar map combinations.

## 10. IR and verifier changes

New ops: `map.make`, `map.get`, `map.contains`, `map.insert`, `map.replace`,
`map.remove`, `list.append`, `list.replace`, `list.remove`,
`collection.detach`, `collection.release`; `list.len` now serves maps too.
Ownership is explicit: loads retain, stores consume, returns transfer,
callee collection parameters are retained by the caller and released by the
callee, slots release at scope/iteration/return boundaries.

Verifier additions: map key/value type agreement, map lookup/result typing,
list mutation element typing, collection-only ownership ops, plus the
existing SSA-uniqueness, dominance, terminator, label, call-signature, and
return checks. Malformed IR is rejected before backend generation.

## 11. Optimizer changes

All collection and ownership operations are side-effecting (never reordered,
duplicated, or removed). Existing constant folding/propagation, DCE,
constant-branch simplification, and unreachable-block removal are unchanged.
`-O0` remains the default.

## 12. Runtime changes

`SuruObject` header with refcount + kind; zero-initialized object body; checked
allocator with live-allocation accounting and test-only failure injection;
list constructors/access/mutation; unified map contains/get/insert/replace/
remove with a single key representation; list/map display; runtime
init/shutdown. Diagnostics name the operation, include `file:line` where
available, and exit nonzero. No LLVM types in the runtime interface.

## 13. Repository changes

From `v0.3.0` to `v0.4.0`: **39 commits, 37 files changed, 3458 insertions,
315 deletions**; 86 tracked files. Added: `tests/collections/test_collections.c`,
`tests/runtime/test_runtime_memory.c`, `scripts/test-v030-baseline.sh`,
`examples/mutable.suru`, `examples/maps.suru`,
`tests/programs/runtime/{missing_key,duplicate_key}.suru`,
`docs/language/spec-0.4.md`, `features-0.4.md`,
`docs/decisions/2026-12-12_memory-management.md`, this report. Modified:
runtime, lexer/parser/AST/semantic/IR/verifier/backend/optimizer, CLI version,
tests, README/CHANGELOG/AGENTS, architecture/IR/optimizer/runtime docs.

## 14. Exact build commands and results

Environment: Linux x86_64; CMake 4.2.3; Ninja 1.13.2; GCC 15.2.0;
LLVM 21.1.8 via `llvm-config-21`.

```
rm -rf build
cmake -G Ninja -S . -B build
cmake --build build
```

Result: configure and build succeeded; **0 warnings, 0 errors**
(`-Wall -Wextra -Wpedantic`).

## 15. Test suite counts and actual outcomes

`ctest` -> **20/20 suites passed, 0 failed, 0 skipped.**

| Suite | Result |
|-------|--------|
| lexer_cases | 24 checks, 0 failures |
| parser_cases | 65 checks, 0 failures |
| semantic_cases | 27 checks, 0 failures |
| functions_cases | 35 checks, 0 failures |
| loops_cases | 12 checks, 0 failures |
| ir_cases | 39 checks, 0 failures |
| optimizer_cases | 31 checks, 0 failures |
| e2e_cases (native) | 60 checks, 0 failures |
| lists_cases | 30 checks, 0 failures |
| collections_cases | 41 checks, 0 failures |
| runtime_memory | 30 checks, 0 failures |
| opt_equivalence | all fixtures equivalent |
| cli_cases | 19 shell checks passed |
| lexer fixture smokes (5) + invalid fixtures (2) | passed |

Totals: **394 C assertions, 0 failures**, plus 19 CLI checks.

## 16. Memory-safety and sanitizer results

`tests/runtime/test_runtime_memory.c` is compiled and linked with
`-fsanitize=address,undefined -fno-omit-frame-pointer` and run with
`ASAN_OPTIONS=detect_leaks=1:abort_on_error=1`. Results: **no AddressSanitizer
or UndefinedBehaviorSanitizer reports**; live-allocation count returns to 0
before shutdown; 1000 list constructions, 500 map lifecycles, COW clone/
release cycles, text-key content lookup, and empty collections all reclaim.
Allocation-failure injection in a forked child exits nonzero, confirming
defined failure behavior. Sanitizers exposed and led to fixing one real defect
(uninitialized map storage fields).

## 17. Native execution evidence

Compiled executables were executed and outputs compared:

| Program | Output |
|---------|--------|
| mutable.suru | `list{80, 90}` / `list{85}` / `list{85}` / `list{85, 100}` |
| maps.suru | `map{text{Amina} to 24, text{Brian} to 29}` / `true` / `24` / replaced map / `map{text{Amina} to 25}` / `map{1 to text{one}, 2 to text{two}}` / `two` |
| empty list/map | `list{}` / `map{}` then appended contents |
| missing key | stderr `...: runtime error: get of a missing map key`, exit 1 |
| duplicate key | stderr `...: runtime error: insert of a duplicate map key`, exit 1 |
| snapshot loop | visits 1,2,3; final list `list{1, 2, 3, 10, 20, 30}` |
| function-local COW | returned length 2, caller still `list{1}` |

All nine examples run successfully.

## 18. `-O0` and `-O1` equivalence

`scripts/check-opt-equivalence.sh` builds every example, valid fixture, and
runtime-error fixture at both levels, then compares stdout, stderr, and exit
status. Result: **all fixtures equivalent**, including missing-key and
duplicate-key programs. Optimizer unit tests confirm collection operations
are retained.

## 19. Historical regression results

- `scripts/test-v010-baseline.sh`: `v0.1.0` worktree builds; 12/12 suites pass.
- `scripts/test-v020-baseline.sh`: `v0.2.0` worktree builds; 17/17 suites pass.
- `scripts/test-v030-baseline.sh`: `v0.3.0` worktree builds; 18/18 suites pass.
- The current tree retains and passes the migrated 0.2/0.3 behavior suites.

## 20. Known bugs and limitations

- Nested collections and sets deferred to 0.5.0.
- Collection equality is not defined; `is`/`differs from` reject collections.
- Maps are not iterable; `repeat each` is List-only.
- `hold` bindings and function parameters cannot be mutated (by design).
- Text values are static literals; there is no text concatenation or dynamic
  string creation yet.
- Reference counting is single-threaded (no atomics).
- No cycle collector: impossible today because collections hold only scalars.
No known incorrect behavior remains in implemented features.

## 21. External dependencies

| Dependency | Role |
|------------|------|
| C11 bootstrap compiler (GCC 15.2.0) | Compiler implementation |
| LLVM 21.1.8 | Native code generation (isolated in backend) |
| System C compiler/linker (`cc`) | Linking executables |
| libc | Runtime and generated programs |
| Linux x86-64 | Target platform |

No new dependencies were introduced.

## 22. C-independence progress

The C bootstrap and LLVM backend remain isolated. Collection semantics live in
SURU IR/runtime interfaces independent of LLVM. The runtime API is documented
for eventual reimplementation in SURU. No new permanent C-specific language
semantics were introduced; reference counting/COW are language-level rules.

## 23. Self-hosting status

**Not self-hosting.** SURU's compiler and runtime are still C11. No SURU
implementation of the compiler exists in this release.

## 24. Release checklist

| Criterion | Result |
|-----------|--------|
| 0.1/0.2/0.3 regression tests pass | PASSED |
| Function parameters/arguments/returns | PASSED |
| Loop behavior and control | PASSED |
| IR represents new constructs | PASSED |
| Expanded verifier | PASSED |
| Optimizer correctness | PASSED |
| `-O0`/`-O1` equivalent behavior | PASSED |
| Native executables run correctly | PASSED |
| CLI compatibility | PASSED |
| Documentation matches implementation | PASSED |
| Clean build | PASSED |
| Release notes and limitations complete | PASSED |
| Annotated `v0.4.0` tag | PASSED |

## 25. Recommendations for SURU 0.5.0

1. Sets (reusing map key/equality/hash machinery) and nested collections with
   a cycle strategy (trial deletion or a tracing fallback).
2. Map/set iteration with a defined element shape and ordering.
3. Collection equality (structural) with an explicit specification.
4. Text construction/concatenation with a defined ownership model to unlock
   real map keys and output.
5. Modules/imports and a small standard library built on the documented
   collection API.
6. Concurrency-safe reference counting (atomics) before any parallel features.
7. Keep expanding negative tests, sanitizer coverage, and equivalence checks
   for every new construction.
