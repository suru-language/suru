# SURU

<p align="center">
  <img src="docs/assets/logo.png" alt="SURU Programming Language" width="600"/>
</p>

SURU is a new general-purpose programming language with an English-inspired syntax.

**SURU 0.1.0** established the compiler pipeline (lexer, parser, semantic
analysis, SURU IR, LLVM backend, runtime, CLI, tests).
**SURU 0.2.0** added typed functions with parameters and return values, loops
with `leave`/`skip`, top-level statements as the entry model, and a
conservative IR optimizer.
**SURU 0.3.0** added immutable list collections (`list{...}`, `List of T`,
`at` indexing, `invoke length using`), `repeat each` iteration, and
unambiguous nested invocation rules.
**SURU 0.4.0** added reference-counted, copy-on-write collections: typed empty
collections, mutable lists, maps, and deterministic reclamation.
**SURU 0.5.0** adds sets, nested collection types and values, iteration over
lists/maps/sets, structural collection equality, and dynamic Text
(`join`, `text_of`, code-point `length`).
**SURU 0.6.0** adds set algebra, efficient text construction and access, sorted
collection views, optimizer folding, and a compiled self-hosted lexer prototype.
**SURU 0.7.0** adds shared global storage, sequential Text iteration, cached
O(1) Text length, and a self-hosted parser prototype.
**SURU 0.8.0** adds modules (`use`/`share`), self-hosted semantic analysis, and
a self-hosted IR construction prototype.
**SURU 0.9.0** adds process builtins (`argument_count`, `argument`,
`fail_with`, `file_exists`), the integrated self-hosted pipeline (real module
loading, semantic-to-IR handoff, SURU IR verifier and optimizer, SIR 1
interchange), and a native backend adapter (`suru sir-build`) that compiles
self-hosted output without the C front end.
**SURU 0.10.0** adds reproducible bootstrap: the self-hosted driver compiles
the whole compiler source to SIR and `suru sir-build` rebuilds it; B0/B1/B2
SIR is byte-identical and B1/B2 executables are byte-identical, proving
self-recompilation (`spec-0.10.md`).
**SURU 0.11.0** adds a SURU-written LLVM IR backend: the self-hosted driver
emits LLVM IR (`--emit=llvm`) from `.suru` or `.sir`, the 54-program corpus
matches `suru build` at `-O0`/`-O1`, and a compiler built through the new
backend reproduces reference SIR and its own `.ll` (fixpoint); C bootstrap,
LLVM tools, and the C runtime remain dependencies (`spec-0.11.md`).
**SURU 0.12.0** migrates selected runtime behavior (Text constructors/join
and Int/Bool/Text set algebra) into SURU source compiled by the LLVM backend
behind the unchanged `suru_*` ABI via a C bridge, adds `--emit=llvm-lib` and
a mixed runtime archive, and fixes LLVM emission performance (~5x faster on
combined compiler source with byte-identical `.ll`); the C runtime
core/platform and LLVM tools remain dependencies (`spec-0.12.md`).
**SURU 0.13.0** expands the SURU runtime subset with code-point Text `at`
and Int/Bool sorted set views behind the unchanged ABI, documents exact
structural-equality semantics and deferred operations, expands differential/
failure-injection/randomized tests, and inlines Text object+bytes allocation
for lower RSS and ~6% faster combined SIR->LLVM emission (`spec-0.13.md`).
**SURU 0.14.0** formalizes memory-safety/ownership/borrowing rules, adds
C and SURU-written ownership verification before/after optimization, audits
runtime memory lifecycle and strengthens null/kind/overflow checks plus a
debug-only lifecycle registry, and adds shared ownership fixtures and stress
tests without changing language syntax, SIR 1, or the 84-symbol runtime ABI
(`spec-0.14.md`, `docs/safety/`).
**SURU 0.15.0** establishes the bounded-memory architecture (no general heap
or GC, static/stack/fixed/region sources), adds bounded provenance/escape
verification and verifier allocation fail-closed hardening, implements a
malloc-free bounded runtime (fixed List of Int stack slice, caller region
prototype, allocation instrumentation) in both C and SURU-written LLVM
backends, and keeps the legacy 0.14 RC/COW runtime as a clearly labelled
compatibility path (`spec-0.15.md`, `docs/safety/*-0.15.md`).
**SURU 0.16.0** expands the allocation-free bounded slice with fixed-capacity
`List of Bool`, bounded static Int/Bool globals (`hold`/`vary`), expanded
provenance/lifetime/escape verification with C/SURU class parity and
structured diagnostics, unified `--bounded-stack-limit` configuration,
canonical invalid-element checks and extended allocation audits
(`spec-0.16.md`, `docs/safety/*-0.16.md`).
**SURU 0.17.0** adds bounded `Text` to the allocation-free slice: static
literals with shared read-only descriptors, local immutable/mutable bindings,
immutable literal globals, Unicode scalar `length` and `at` views, `repeat
each` iteration, bounded `show`, equality, capacity-inferred stack `join` /
Int/Bool `text_of`, provenance/lifetime/escape verification with C/SURU parity
(including self-referential capacity rejection), and C + SURU-written LLVM
backend lowering with no legacy Text/heap calls (`spec-0.17.md`,
`docs/safety/*-0.17.md`, `docs/compiler/*-0.17.md`, `docs/runtime/*-0.17.md`).
**SURU 0.18.0** adds interprocedural bounded `Text` borrowing and CFG-based
lifetime verification: borrowed read-only Text parameters, conservative
borrowed returns (static literal, parameter, parameter-derived views, nested
verified calls; local stack returns rejected `text-return-local`), function
lifetime summaries with recursive fixed-point failure
(`text-recursive-summary-unknown`), module-qualified Text calls, a caller-owned
out-descriptor function ABI, new diagnostics (`text-borrow-invalid`,
`text-borrow-escape`, `text-lifetime-conflict`, `text-summary-unknown`), and
C/SURU verifier + backend parity (`spec-0.18.md`, `docs/safety/*-0.18.md`,
`docs/compiler/*-0.18.md`, `docs/runtime/borrowed-text-boundaries-0.18.md`).
**SURU 0.19.0** adds fixed-capacity local `List of Text` to the strict slice:
inline 40-byte bounded Text descriptors after a 16-byte header (`16 + cap*40`
bytes), `list{...}`/`empty List of Text`, `length`, checked `at` (descriptor
copy), `append`, `replace`, `remove`, `repeat each` and structural equality;
per-list conservative element-origin CFG tracking allowing static/global,
borrowed-parameter/parameter-derived and straight-line local stack Text
elements while rejecting unknown origins, iteration-view insertion,
loop-reused local Text, list escapes and user copy/alias; C reference and
SURU-written runtime/verifier/backend parity with allocation-free audits
(`spec-0.19.md`, `docs/safety/*-0.19.md`, `docs/compiler/*-0.19.md`,
`docs/runtime/bounded-list-text-0.19.md`).
**SURU 0.21.0** adds bounded `map.sorted_keys` (fresh bounded `List of Int`
with source-Map capacity, insertion-sort runtime, backends), explicit
collection provenance states with up to 8 path-exclusive alternatives,
exact per-index `List of Text` element origins (constant
replace/remove/append with conservative dynamic fallback), and canonical
structured verifier diagnostics (`verify_failure class=... function=...
line=... op=... variable=...`, C/SURU parity, default output unchanged)
(`spec-0.21.md`, `docs/safety/*-0.21.md`, `docs/compiler/*-0.21.md`,
`docs/runtime/*-0.21.md`).
**SURU 0.20.0** adds fixed-capacity local `Map of Int to Int/Bool` and `Set
of Int/Bool` to the strict `--bounded` slice: dense insertion-order storage
(`16 + cap*16` Map, `16 + cap*8` Set; capacity `max(8,count)`/8, limit
1,048,576), `map{...}`/`set{...}`/typed empties, `length`, `contains`,
`get`, `insert`, `replace`, `remove`, `add`, `discard`, `key_at`, `at`,
`repeat each`, unordered equality, Set `union`/`intersection`/`difference`
and `sorted`; single-identity CFG ownership/provenance with snapshot freeze,
local-only escape rules, and compile-time duplicate/provenance/capacity
rejection; allocation-free `bounded_coll` runtime with new duplicate/missing
map key error codes (19/20); C reference and SURU-written LLVM backend
parity (`spec-0.20.md`, `docs/safety/*-0.20.md`,
`docs/compiler/*-0.20.md`, `docs/runtime/bounded-map-set-0.20.md`).

## Status (0.21.0; released)

| Area | Status |
|------|--------|
| Lexer | Implemented |
| Parser / AST | Implemented (0.2 grammar: `weave`, `taking`/`gives`, parens, loops) |
| Semantic analysis | Implemented (signatures, arity/types, return paths, globals) |
| Intermediate representation | Implemented (typed functions, calls, returns, loops/back-edges) |
| IR verifier | Implemented (signatures, arity, return types, CFG) |
| Lists / iteration | Implemented (`list{...}`, `at`, `length`, `repeat each`) |
| Empty collections | Implemented (`empty List of T`, `empty Map of K to V`) |
| Mutable lists | Implemented (`append`, `replace`, `remove`, COW) |
| Maps | Implemented (`map{...}`, `contains`, `get`, `insert`, `replace`, `remove`) |
| Memory | Implemented (reference counting + copy-on-write) |
| Nested collections | Implemented (arbitrary depth) |
| Sets | Implemented (`set{...}`, `Set of T`, add/discard/contains) |
| Set algebra | Implemented (`union`, `intersection`, `difference`) |
| Collection iteration | Implemented (List elements, Map keys, Set elements) |
| Structural equality | Implemented (ordered lists; unordered maps/sets) |
| Dynamic Text | Implemented (`join`, `text_of`, code-point `length`) |
| Text iteration | Implemented (`repeat each` over Text, O(n)) |
| Global storage | Implemented (shared program-wide slots, init trap) |
| Text access/construction | Implemented (`at`, `gather`, `read_text`) |
| Sorted collection views | Implemented (`sorted`, `sorted_keys`) |
| Optimizer | Implemented (`-O0` default, `-O1` conservative passes) |
| LLVM backend | Implemented (params, calls, returns, PIC objects) |
| Minimal runtime | Implemented (`show` primitives) |
| CLI | Implemented (`version/tokens/check/ir/build/run`, `-O0/-O1`) |
| Self-hosted lexer | Implemented (prototype, differential-tested) |
| Self-hosted parser | Implemented (full grammar, AST differential-tested) |
| Self-hosted semantic analyzer | Implemented (prototype, differential-tested) |
| Self-hosted IR construction | Implemented (prototype, differential-tested) |
| Self-hosted IR verifier | Implemented (prototype, canonical error classes) |
| Self-hosted optimizer | Implemented (prototype, byte-identical `-O1` parity) |
| Modules (`use`/`share`) | Implemented (`modules-spec-0.8.md`) |
| Process builtins | Implemented (`argument_count`, `argument`, `fail_with`, `file_exists`; `spec-0.9.md`) |
| SIR 1 interchange | Implemented (writer + C/SURU readers; `sir-dump`/`sir-verify`/`sir-build` CLI) |
| Self-hosted native gate | Implemented (all corpus programs build from SIR at `-O0`/`-O1` and behave identically) |
| Integrated self-hosted driver | Implemented (`--emit=ast\|sem\|ir\|ir-verified\|optimized\|sir`, `-O0/-O1`) |
| Sanitizers | Implemented (ASan+UBSan C SIR adapter/verifier; leak-checked SURU pipeline) |
| Bootstrap (B0->B1->B2) | Implemented (`scripts/bootstrap-0.10.sh`; byte-identical cross-gen SIR, B1==B2 executable) |
| Bootstrap harness | Implemented (`scripts/check-bootstrap-0.10.sh`, CTest `bootstrap_0_10`) |
| LLVM backend (SURU-written) | Implemented (`compiler/selfhost/backend/llvm/`; `--emit=llvm`; 9 units, all SIR 1 opcodes) |
| LLVM backend differential | Implemented (`scripts/check-llvm-backend.sh`, CTest `llvm_backend`; 54 programs x `-O0`/`-O1`) |
| LLVM backend self-build | Implemented (`scripts/check-llvm-selfbuild.sh`, CTest `llvm_selfbuild`; `build/backend/record.json`) |
| LLVM backend reliability | Implemented (`scripts/check-llvm-reliability.sh`, CTest `llvm_reliability`) |
| LLVM backend benchmark | Recorded (`reports/bench-llvm-backend-0.13.md`; inline Text allocation: 15,986 -> 15,120 ms emission, ~57.5 MB peak RSS, scaling gate PASS) |
| Runtime layering + bridge | Implemented (`runtime/runtime_platform.*`, `runtime/runtime_bridge.c`, C-only + mixed archives) |
| SURU runtime subset | Implemented (`runtime/suru/{text,set_algebra}.suru`; 0.12 Text constructors/join + typed set algebra; 0.13 Text `at` + Int/Bool sorted set views) |
| Runtime tests | Implemented (`runtime_values` 803 checks, `runtime_inventory`, `runtime_differential` 39 checks incl. deterministic archive rebuild; `runtime_memory` green) |
| Memory-safety foundation | Implemented (formal safety/ownership/borrowing/invariants/unsafe-boundary docs, hybrid RC+COW ADR, C+SURU ownership verifiers integrated before/after optimization, 12 ownership fixtures C/SURU agreement, runtime validation/overflow fixes, `SURU_RUNTIME_DEBUG` lifecycle registry, `runtime_safety`/`runtime_debug` stress tests) |
| Ownership checks | Implemented (use-after-release, double-release, borrowed release/return, missing transfer/cleanup, transfer reuse, CFG join/loop mismatch, shared mutation, globals; C class diagnostics, SURU class parity) |
| Deferred runtime items | Documented (`suru_text_gather`, `suru_map_sorted_keys`, Text/nested sorted views, structural equality kept C with exact semantics) |
| `--emit=llvm-lib` | Implemented (declared functions only; rejects entry statements/globals) |
| 0.2.0 release | Released (`v0.2.0`) |
| 0.3.0 release | Released (`v0.3.0`) |
| 0.4.0 release | Released (`v0.4.0`) |
| 0.5.0 release | Released (`v0.5.0`) |
| 0.6.0 release | Released (`v0.6.0`) |
| 0.7.0 release | Released (`v0.7.0`) |
| 0.8.0 release | Released (`v0.8.0`) |
| 0.9.0 release | Released (`v0.9.0`) |
| 0.10.0 release | Released (`v0.10.0`) |
| 0.11.0 release | Released (`v0.11.0`) |
| 0.12.0 release | Released (`v0.12.0`) |
| 0.13.0 release | Released (`v0.13.0`; baseline re-run 44/44 green) |
| 0.14.0 release | Released (`v0.14.0`; baseline script 47/47 green) |
| 0.15.0 release | Released (`v0.15.0`; baseline script 49/49 green) |
| 0.16.0 release | Released (`v0.16.0`; baseline script 49/49 green) |
| 0.17.0 release | Released (`v0.17.0`; baseline script 49/49 green) |
| 0.18.0 release | Released (`v0.18.0`; baseline script 49/49 green, 1646.79 s) |
| 0.19.0 release | Released (`v0.19.0`; baseline script 49/49 green, 1252.51 s) |
| 0.20.0 release | Released (`v0.20.0`; baseline script 49/49 green, 2949.73 s, 0 warnings) |
| 0.21.0 release | Released (`v0.21.0`; bounded/selfhost/llvm/runtime suites and bounded harness green, 0 warnings) |
| Bounded Map/Set of primitives slice (0.20) | Prototype/implemented slice: fixed-capacity local `Map of Int to Int/Bool` and `Set of Int/Bool` (dense insertion-order `16+cap*16` / `16+cap*8` bytes), `map`/`set` literals, typed empties, length/contains/get/insert/replace/remove/add/discard/key_at/at, `repeat each`, unordered equality, Set union/intersection/difference and sorted; single-identity CFG ownership/provenance with snapshot freeze, mutation-during-iteration rejection, local-only escape rules and capacity inference; allocation-free `bounded_coll` runtime (error codes 19/20); C/SURU verifier+runtime+backend parity, allocation-free audits; Map/Set params/returns/globals/nesting/Text, `map.sorted_keys`, user copy/alias, dynamic growth, SIR 2 rejected/deferred; legacy 84-symbol runtime remains default |
| Bounded List of Text slice (0.19) | Prototype/implemented slice: fixed-capacity local `List of Text` (inline 40-byte descriptors, 16+cap*40 bytes), construction/empty list/length/checked at/append/replace/remove/iteration/equality, per-list element-origin CFG tracking (static/global/borrowed-parameter/parameter-derived/straight-line local stack), C/SURU verifier+runtime+backend parity, allocation-free audits; List of Text params/returns/globals/nesting/Map/Set, user list copy/alias, iteration-view insertion, loop-reused local insertion, Text collections/Map/Set/nested, `read_text`, dynamic growth, SIR 2 rejected/deferred; legacy 84-symbol runtime remains default |
| Bounded Text borrowing slice (0.18) | Prototype/implemented slice: borrowed Text parameters, static/parameter-derived borrowed returns, CFG provenance/lifetime dataflow, function summaries with recursive fixed point, module-qualified calls, caller-owned out-descriptor ABI, C/SURU parity; `join` with unknown-bound borrowed operand, Text collections/globals of borrowed Text, `char_code`/`gather`/`read` on borrowed Text, `fail_with`, dynamic growth, regions, SIR 2 still rejected/deferred; legacy 84-symbol runtime remains default |
| Bounded Text slice (0.17, extended in 0.18) | Prototype/implemented slice: static literal descriptors, local bindings/rebinding, immutable literal globals, scalar `length`/`at`, `repeat each`, `show`, equality, capacity-inferred stack `join`/`text_of`, Text provenance/lifetime/escape verification C/SURU parity, allocation-free runtime/audits; Text params/returns and interprocedural CFG lifetimes implemented in 0.18; Text collections, `read_text`, dynamic growth, SIR 2 still rejected/deferred; legacy 84-symbol runtime remains default |
| Expanded bounded slice (0.16) | Prototype/implemented slice: bounded List of Bool, bounded Int/Bool static globals, unified stack-limit flag, C/SURU parity classes/OOM diagnostics, allocation audits; Text/Map/Set/nested/regions source still deferred; legacy 84-symbol runtime remains default |
| Bounded memory foundation (0.15) | Prototype/implemented slice: fixed-capacity List of Int on stack via `--bounded` C/driver LLVM backends, caller-region C prototype, malloc-free runtime archive, allocation probe, verifier provenance/escape + OOM hardening; Text/Map/Set/nested/global static slice deferred; legacy 84-symbol runtime remains default |

## Building

Requirements: CMake 3.10+, a C11 compiler, Ninja, and LLVM 21
(`llvm-config-21` on PATH).

```bash
mkdir build && cd build
cmake -G Ninja ..
ninja
```

## Using the compiler

```bash
./build/compiler/suru version
./build/compiler/suru check  examples/hello.suru
./build/compiler/suru ir     examples/hello.suru --optimized
./build/compiler/suru build  examples/hello.suru -o /tmp/hello -O1
./build/compiler/suru run    examples/functions.suru
./build/compiler/suru run    examples/lists.suru
./build/compiler/suru run    examples/iteration.suru
```

Run the test suite:

```bash
cd build && ctest --output-on-failure
```

Reproduce the preserved v0.1.0, v0.2.0, and v0.3.0 baselines (from their
git tags):

```bash
./scripts/test-v010-baseline.sh
./scripts/test-v020-baseline.sh
./scripts/test-v030-baseline.sh
./scripts/test-v040-baseline.sh
```

## Language example (0.2)

```suru
weave add taking left as Int, right as Int gives Int
    give left plus right
finish weave

vary count as 1
repeat while count at most 3
    show invoke add using count, 10
    set count to count plus 1
finish repeat

hold scores as list{80, 90, 75}
repeat each score in scores
    show score
finish repeat

vary ages as empty Map of Text to Int
invoke insert using ages, text{Amina}, 24
show invoke get using ages, text{Amina}

vary tags as empty Set of Text
invoke add using tags, text{alpha}
show invoke join using text{tags: }, invoke text_of using 1
```

Top-level statements are the program body (no `main` function). Functions are
declared with `weave` and ended with `finish weave`.

See `docs/language/spec-0.9.md` for the language specification,
`docs/language/spec-0.10.md` for the bootstrap architecture and gates,
`docs/language/spec-0.11.md` for the LLVM backend,
`docs/language/spec-0.12.md` for the initial runtime migration, and
`docs/language/spec-0.13.md` for expanded runtime migration and equality
semantics, and `docs/language/spec-0.14.md` with `docs/safety/*-0.14.md`
and `docs/compiler/ownership-*-0.14.md` for memory safety and ownership
verification (see `docs/runtime/` for runtime architecture/ownership/testing
and the 0.13/0.14 decision records).

## Repository layout

- `compiler/` - the bootstrap C compiler
- `runtime/` - minimal runtime library
- `tests/` - automated test suites
- `scripts/` - baseline, CLI, and optimization-equivalence checks
- `docs/` - specification, architecture, optimizer, decision records
- `examples/` - example SURU programs

## License

MIT. See `LICENSE`.
