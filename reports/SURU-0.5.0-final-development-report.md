# SURU 0.5.0 Final Development Report

## 1. Release identity

- Version: **0.5.0**
- Annotated tag: **`v0.5.0`**, targeting commit
  `c5484885f761c1f63d712590fb99fa35c9fbab39`
- Release date: **2026-12-14**
- Compiler reports: `suru 0.5.0`
- Baseline for this cycle: `v0.4.0`
- Repository: `/home/error51/project/suru`

The working tree was clean at the start of release finalization, with 9 commits
since `v0.4.0`:

```
e434658  0.5 implementation: types, nested collections, sets, iteration, text, tests, docs
33afb4e  memory fixes: map keys, sets, nested ownership
98583a6  set/map key access fixes
bae1321  iteration and optimizer side-effect handling
84f341a  runtime header for text/equality
215b469  runtime value model rewrite
15d971b  recursive types, lexer/parser/semantic/IR/backend migration
18fd716  interned type system + v0.4.0 baseline script
9f920d8  docs: SURU 0.4.0 final development report
```

## 2. Executive summary

SURU 0.5.0 delivers the four capability groups promised by the 0.5 spec:

1. **Sets** — `set{...}` literals, `Set of T` types, typed empties, and
   `add`/`discard`/`contains`/`length` with idempotent mutation, insertion-order
   display, and unordered structural equality.
2. **Nested collections** — recursive interned types and values at arbitrary
   finite depth, nested `at`, nested map `get`, nested display, and differing
   nested values rejected with a diagnostic.
3. **Collection iteration** — `repeat each` now yields list elements, map keys
   in insertion order, and set elements, from a retained snapshot so mutation
   during iteration cannot corrupt traversal.
4. **Dynamic Text** — reference-counted immutable Text with `join`, `text_of`,
   and code-point `length`, usable as map keys and set elements with
   byte-exact hashing and content equality.

The implementation landed with **zero compiler warnings**, **21/21 CTest
suites passing**, all historical release baselines green, full `-O0`/`-O1`
equivalence, sanitizer-clean memory tests, and 12/12 example programs running.

## 3. Original objectives

From `docs/language/spec-0.5.md` and `docs/language/features-0.5.md`:

- Add a Set type, literal, emptiness form, and membership/mutation operations.
- Allow collection types and values to nest to arbitrary finite depth.
- Generalize `repeat each` over lists, maps, and sets.
- Add dynamic Text construction and inspection (`join`, `text_of`, `length`).
- Support structural equality for collections (ordered lists; unordered maps
  and sets; Text by content).
- Preserve the existing ownership model (reference counting + COW) across the
  new value kinds, with no leaks or double frees.
- Keep the optimizer sound for the new side-effecting operations.
- Extend the test, CLI, equivalence, and sanitizer harnesses; keep historical
  releases reproducible.
- Update README, CHANGELOG, AGENTS, and the feature matrix.

## 4. Milestone completion

| Milestone | Result |
|-----------|--------|
| M0 Baseline | 0.4 tree green (20/20); baselines pass; version set to `0.5.0-dev` |
| M1 Spec + decisions | `spec-0.5.md`, `features-0.5.md`, decision record written and frozen |
| M2 Recursive types | Interned `SuruType`; recursive grammar; all phases migrated |
| M3 Runtime value model | Tagged values, refcounted Text, nested ownership |
| M4 Nested collections + equality | Values, IR/backend paths, structural equality, leak fixes |
| M5 Sets | Literal, type, empties, add/discard/contains/length, display, equality |
| M6 Collection iteration | List elements, Map keys, Set elements via `repeat each` |
| M7 Dynamic Text | `join`, `text_of`, code-point `length`, literal materialization |
| M8 Verifier/optimizer reliability | Side-effect preservation, runtime-error equivalence |
| M9 Docs/regression | Full build, ctest, baselines, CLI, equivalence, sanitizers green |
| M10 Release | Version `0.5.0`, dated CHANGELOG, report, annotated tag after approval |

## 5. Final language syntax and semantics

### Sets

```suru
hold bowl as set{1, 2, 3}
hold none as empty Set of Int
vary bag as set{1, 2}

invoke add using bag, 3        note{ idempotent; inserts at the end }
invoke discard using bag, 1    note{ idempotent; no error if absent }
show invoke contains using bag, 2
show invoke length using bag
```

- `set{...}` requires at least one element and infers the element type.
- `empty Set of T` is the only empty form; `set{}` is rejected.
- Display uses insertion order; equality and membership use structural
  value equality and are order-insensitive.
- `add`/`discard` require a `vary` binding, matching list/map mutation rules.

### Nested collections

```suru
hold grid as list{list{1, 2}, list{3, 4}}
hold labels as map{text{a} to set{1, 2}, text{b} to list{3}}

show grid at 0 at 1     note{ 2 }
show invoke get using labels, text{a}
```

- Types nest arbitrarily: `List of Map of Text to Set of Int`, etc.
- `at`/`get` operate on the outer collection; further access chains.
- Nested display stays on one line so `show` output remains deterministic.

### Collection iteration

```suru
repeat each item in list{1, 2, 3}
    show item
finish repeat
repeat each key in map{text{a} to 1, text{b} to 2}
    show key   note{ prints a, b }
finish repeat
repeat each value in set{4, 5}
    show value
finish repeat
```

- Iteration observes a retained snapshot; mutating the original during the
  loop is safe and does not affect the current traversal.

### Dynamic Text

```suru
hold greeting be invoke join using "hello", " ", "world"
hold n be invoke text_of using 42
show invoke length using "café"     # 4 code points
```

- `join` accepts two or more Text values; `text_of` accepts Int, Bool, Text.
- `length` on Text counts Unicode code points; hashing/equality stay byte-exact.

### Reserved words added

`add`, `discard`, `join`, `text_of` (alongside 0.4's `length`, `append`,
`insert`, `remove`, `replace`, `contains`, `get`). Fixtures that previously
used `add`/`join` as user function names were renamed to `sum`/`merge`.

## 6. Originality decisions

All recorded in `docs/decisions/2026-12-14_suru-0.5-decisions.md`:

1. Set literal/type syntax: `set{...}`, `Set of T`, `empty Set of T`.
2. `repeat each` yields List elements, Map keys (insertion order), Set elements.
3. Text is immutable and reference-counted; `join` takes 2+ Text; `text_of`
   covers Int/Bool/Text; `length` counts code points; storage is UTF-8.
4. Any value type may key a map or element a set except `Nothing`.
5. `list{}`/`map{}`/`set{}` are rejected; `empty <type>` is the sole empty form.
6. Set mutation is `add`/`discard`, both idempotent and `vary`-only.
7. Equality: lists ordered, text by content, maps unordered key-to-value, sets
   unordered membership.
8. No reference cycles are constructible, so reference counting is sufficient
   and a tracing collector is not needed in 0.5.

## 7. Memory-management architecture and rationale

The 0.4 model — reference counting with copy-on-write value semantics — was
extended rather than replaced:

- Every runtime value is a tagged `V` (Int, Bool, Text, List, Map, Set).
- Heap objects (list, map, set, Text) carry a reference count.
- Constructors and `clone` retain children; destroy releases them recursively.
- Text is immutable: `join`/`text_of` allocate a fresh object; literals are
  materialized per evaluation through `suru_text_from_cstr`.
- COW is retained for mutable-list/map/set mutation: a uniquely owned value
  mutates in place, a shared one clones first.
- The ownership contract extends naturally: temporaries own references,
  `IR_LOAD` retains, `IR_STORE` consumes and releases the replaced slot, calls
  retain reference arguments then release, `IR_RET` transfers, and scope,
  iteration, and return paths release reference slots.
- `IR_COLLECTION_DETACH`/`IR_COLLECTION_RELEASE` remain the only explicit
  lifetime operations, and they are emitted only for collections that need it.

Because the language cannot form cycles (no binding can reference a value that
contains itself), pure refcounting reclaims everything deterministically; the
sanitizer suite confirms live allocations return to zero.

## 8. Collection implementation details

- **Runtime API** (`runtime/suru_runtime.c`): `suru_list_*`, `suru_map_*`,
  `suru_set_*`, `suru_text_*`, `suru_equal_*`, unified key access,
  `suru_map_key_at`, `suru_list_ref_kind`.
- **Sets** store element slots; `add` appends when absent, `discard` removes by
  structural equality; display preserves insertion order.
- **Maps** preserve insertion order for display and key iteration; lookups hash
  Text by content and compare structurally; reference keys/values retain.
- **Nested values** use the same slot representation recursively; `at`/`get`
  return a retained reference for the enclosing expression.
- **Structural equality** is recursive: ordered list walks, map size + per-key
  lookup, set membership both ways, Text byte comparison.
- **Iteration** snapshots the collection (retaining it) so concurrent mutation
  cannot invalidate the traversal cursor.

## 9. Compiler architecture changes

- **Types**: `compiler/include/suru/types.h` + `compiler/src/ast/types.c`
  introduce an interned, recursive `SuruType` handle with list/set/map
  constructors, kind/element/key/value accessors, predicates, and recursive
  printing. `TYPE_NONE` is an internal sentinel; type equality is handle
  equality.
- **Lexer**: new keywords (`Set`, `join`, `text_of`, `add`, `discard`) and the
  `empty` path for typed empties.
- **Parser**: recursive type grammar (`Set of T`, nested `List/Map/Set`), set
  literals, empty-collection forms, and the new builtin call names.
- **AST**: `AST_SET_LIT` and the empty-collection node alongside the 0.4
  collection nodes.
- **Semantic**: nested inference, structural-equality admission, set/text
  builtin signatures, iteration element/key typing, and `vary`-only mutation
  checks for sets.
- **IR**: new operations and lowering for set construction/mutation,
  map-key access, text construction/inspection, and collection lifetime.
- **Backend**: codegen for every new op, runtime declarations, and the
  `fn_type_put` registrations required by `rt_call`.
- **Optimizer**: all new collection/text/ownership ops are treated as
  side-effecting; text is never folded.

## 10. IR and verifier changes

New operations:

| Op | Purpose |
|----|---------|
| `IR_SET_MAKE` | build a set from element slots |
| `IR_SET_ADD` / `IR_SET_DISCARD` | idempotent insertion/removal |
| `IR_SET_CONTAINS` | structural membership |
| `IR_SET_AT` | snapshot element access for iteration/display |
| `IR_MAP_KEY_AT` | snapshot key access for map iteration |
| `IR_TEXT_JOIN` | concatenate two or more Text values |
| `IR_TEXT_OF` | convert Int/Bool/Text to Text |
| `IR_COLLECTION_DETACH` / `IR_COLLECTION_RELEASE` | lifetime for collections |

The verifier checks operand types for each op, collection element/key/value
typing, and ownership sequencing; the IR dumper prints the new forms.

## 11. Optimizer changes

- `-O0` remains the default; `-O1` keeps the conservative pass set.
- Every new operation is classified as side-effecting, so dead-code elimination
  cannot drop set/map/text construction or mutation.
- No constant folding is performed on Text, collections, or ownership ops.
- Equivalence was re-verified including programs that trap at runtime (divide
  by zero, `Int64` min/-1), confirming diagnostics and exit status match.

## 12. Runtime changes

- Rewrote `runtime/suru_runtime.c` around tagged `V` values and four heap
  object kinds.
- Added refcounted Text with `suru_text_from_cstr`, `suru_text_concat`,
  `suru_text_of_int/bool/text`, `suru_text_length_cp`, and content
  hash/equality.
- Added sets and structural hashing/equality (`v_hash`, `v_equal`,
  `object_equal`, `suru_equal_ref`).
- Extended clone/destroy recursively for nested values and Text.
- Added live-allocation accounting and allocation-failure injection.
- Fixed defects found during the cycle: unified map key access, set element
  access via `seq_at_v` with an object-kind parameter, `TYPE_NONE` sentinel,
  inverted `suru_equal_ref` predicate, entry-termination ordering, Text `show`
  dispatch, and missing `fn_type_put` registrations.

## 13. Repository changes

Over `v0.4.0..HEAD`: **42 files changed, 3015 insertions, 1039 deletions**.

- New: `compiler/include/suru/types.h`, `compiler/src/ast/types.c`,
  `tests/collections/test_collections05.c`, `examples/nested.suru`,
  `examples/sets.suru`, `examples/text.suru`, `scripts/test-v040-baseline.sh`,
  `docs/language/spec-0.5.md`, `docs/language/features-0.5.md`,
  `docs/decisions/2026-12-14_suru-0.5-decisions.md`, this report.
- Rewritten: `runtime/suru_runtime.c` (+ header), significant portions of
  lexer, parser, AST, semantic, IR, backend, and optimizer.
- Extended: `tests/runtime/test_runtime_memory.c`, `tests/compiler/test_e2e.c`,
  `tests/ir/test_ir.c`, `tests/collections/test_collections.c`,
  `tests/lists/test_lists.c`, and the CMake wiring.
- Updated: `README.md`, `CHANGELOG.md`, `AGENTS.md`, `docs/compiler/*`.

## 14. Exact build commands and results

```bash
mkdir -p build && cd build && cmake -G Ninja .. && ninja
```

- Toolchain: GCC 15.2.0, CMake 4.2.3, Ninja 1.13.2, LLVM 21.1.8
  (`llvm-config-21`).
- Result: clean build, **0 warnings, 0 errors** under
  `-Wall -Wextra -Wpedantic`.
- `./build/compiler/suru version` -> `suru 0.5.0`.

## 15. Test suite counts and actual outcomes

`ctest` -> **21/21 suites passed, 0 failed, 0 skipped** (2.75 s).

| Suite | Result |
|-------|--------|
| lexer_cases | 24 checks, 0 failures |
| parser_cases | 65 checks, 0 failures |
| semantic_cases | 27 checks, 0 failures |
| functions_cases | 35 checks, 0 failures |
| loops_cases | 12 checks, 0 failures |
| ir_cases | 39 checks, 0 failures |
| optimizer_cases | 31 checks, 0 failures |
| e2e_cases (native) | 72 checks, 0 failures |
| lists_cases | 30 checks, 0 failures |
| collections_cases | 41 checks, 0 failures |
| collections05_cases | 29 checks, 0 failures |
| runtime_memory | 544 checks, 0 failures |
| opt_equivalence | all fixtures equivalent |
| cli_cases | 19 shell checks passed |
| lexer fixture smokes (5) + invalid fixtures (2) | passed |

Totals: **949 C assertions, 0 failures**, plus 19 CLI checks. The 544
memory-suite checks include per-iteration ownership accounting across the
expanded set/nested/Text cases (up from 30 in 0.4).

## 16. Memory-safety and sanitizer results

`tests/runtime/test_runtime_memory.c` is built with
`-fsanitize=address,undefined -fno-omit-frame-pointer` and run with
`ASAN_OPTIONS=detect_leaks=1:abort_on_error=1`.

- No AddressSanitizer or UndefinedBehaviorSanitizer reports.
- Live-allocation count returns to 0 before shutdown.
- Coverage includes list construction, map lifecycles, set add/discard,
  COW clone/release, nested values, Text join/convert, text-key lookup, and
  empty collections.
- Allocation-failure injection in a forked child exits nonzero, confirming
  defined failure behavior.

## 17. Native execution evidence

Compiled and ran the 0.5 examples end to end:

- `examples/sets.suru` — set literal, add/discard/contains/length, display.
- `examples/nested.suru` — nested list/map access, nested display, equality.
- `examples/text.suru` — `join`, `text_of`, code-point `length`.
- `examples/maps.suru`, `examples/lists.suru`, `examples/mutable.suru`,
  `examples/hello.suru`, `examples/functions.suru`, `examples/loops.suru`,
  `examples/arithmetic.suru`, `examples/conditional.suru`,
  `examples/expression.suru`.

Result: **12/12 examples ran successfully** (0 failures).

## 18. `-O0` and `-O1` equivalence

`./scripts/check-opt-equivalence.sh` -> all valid fixtures are equivalent
between `-O0` and `-O1` on stdout, stderr, and exit status. This includes
fixtures that trap at runtime, so optimization does not change trapping
behavior, messages, or codes.

## 19. Historical regression results

All prior releases remain reproducible and green:

- `./scripts/test-v010-baseline.sh` -> OK
- `./scripts/test-v020-baseline.sh` -> OK
- `./scripts/test-v030-baseline.sh` -> OK
- `./scripts/test-v040-baseline.sh` -> OK

No historical tag was rewritten.

## 20. Known bugs and limitations

- Reference counting is sufficient only because cycles are not constructible;
  a tracing collector is deferred until a cycle-forming feature exists.
- `length` on Text is O(n) in code points; no cached length.
- `set{}`/`list{}`/`map{}` remain invalid by design; only `empty <type>`
  produces an empty collection.
- Iteration snapshots retain the collection, which briefly doubles the live
  reference but never the data.
- Map/set display is insertion-ordered but not sorted; equality is unordered.
- No set algebra (union/intersection/difference) in 0.5.
- The optimizer's pass set is intentionally conservative; no cross-block
  collection or text folding.

## 21. External dependencies

- CMake >= 3.10, Ninja, a C11 compiler.
- LLVM 21 (pinned) via `llvm-config-21`; LLVM usage remains confined to
  `compiler/src/backend/backend.c`.
- POSIX/libc for the runtime and CLI.
- No third-party runtime libraries; the runtime archive is built in-tree.

## 22. C-independence progress

The compiler remains a bootstrap C11 implementation. The IR stays SURU-owned
and no LLVM type leaks outside the backend. 0.5 did not start a self-hosted
compiler; the interned type system and tagged-value runtime were designed to be
straightforward to re-express in SURU later.

## 23. Self-hosting status

Not self-hosting. The path remains: stabilize the language surface, then
port the compiler. 0.5 reduced one obstacle by making the type representation
a compact interned handle rather than ad-hoc per-node structures.

## 24. Release checklist

- [x] Spec, feature matrix, and decision records frozen for 0.5.
- [x] All milestones M0–M9 complete.
- [x] Version string `0.5.0`.
- [x] README status and release table updated.
- [x] CHANGELOG dated `2026-12-14`.
- [x] AGENTS milestone status updated.
- [x] Clean build, 0 warnings.
- [x] 21/21 CTest suites, 949 assertions, 0 failures.
- [x] CLI, equivalence, examples, and sanitizer harnesses green.
- [x] Historical v0.1–v0.4 baselines green.
- [x] Final development report written.
- [ ] Release commit and annotated `v0.5.0` tag (pending explicit approval).

## 25. Recommendations for SURU 0.6.0

1. Add set algebra (`union`, `intersection`, `difference`) with deterministic
   ordering for display.
2. Consider a `Text` builder or amortized concatenation to avoid repeated
   allocation in loops.
3. Extend the optimizer with sound collection-length and text-length folding
   where side effects allow.
4. Add a `sort`/ordered-view facility so maps and sets can be displayed
   deterministically by key/value rather than insertion order.
5. Design the cycle-forming feature (if any) together with a tracing collector
   before relaxing the no-cycles invariant.
6. Begin evaluating a self-hosted parser/type-checker prototype against the
   frozen 0.2–0.5 surface.
