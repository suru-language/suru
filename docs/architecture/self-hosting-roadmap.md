# SURU Self-Hosting Roadmap

This document records the staged migration from the C11 bootstrap compiler to a
compiler written in SURU. It is directional; a stage is complete only when its
implementation is compiled by SURU, tested, and shown equivalent to the C
component on shared fixtures.

| Stage | Component | Status in 0.13 |
|-------|-----------|---------------|
| 1 | Lexer | **Prototype complete.** `compiler/selfhost/lexer` matches the C lexer's canonical output, including `use`/`share` keywords, `.`, and the 0.9 process builtins. |
| 2 | Parser | **Prototype complete.** `compiler/selfhost/parser` covers the 0.8 grammar (`use`, `share`, dotted module references) and the 0.9 builtins, and matches the C parser's canonical AST records on the shared corpus. |
| 3 | Type checker / semantic analysis | **Prototype complete.** `compiler/selfhost/semantic` matches the C analyzer's canonical semantic records on the shared corpus, including `use`/`share` module resolution (corpus registry and real filesystem modes) and the process builtins; the semantic-to-IR handoff store is populated (M3). |
| 4 | IR construction | **Prototype complete.** `compiler/selfhost/ir` emits canonical IR text that is byte-identical to `suru ir` over the shared corpus: expressions, typed functions, globals, `repeat while`/`repeat each`, `choose`, builtins (including `args.count`, `args.arg`, `fail_with`, `file.exists`), collection mutation, module programs (`use`/`share`), and scope-exact ownership releases (`give`, `leave`/`skip`, function end, entry end, hidden loop slots, parameter releases). |
| 5 | IR verification | **Prototype complete.** `compiler/selfhost/verify` accepts the whole corpus and classifies 12 malformed in-memory fixtures with canonical error classes (M5). |
| 6 | Optimization | **Prototype complete.** `compiler/selfhost/optimizer` ports the C passes and produces byte-identical `-O1` IR to `suru ir --optimized` (M6). |
| 7 | Backend interface | **Prototype complete via SIR.** `suru sir-build` reads SIR 1 into the C `IrModule`, then runs the C verifier, optimizer, and LLVM backend with no C front end (M7/M8). |
| 8 | Compiler driver | **Prototype complete.** `compiler/selfhost/driver/main.suru` runs the whole pipeline on one entry file and emits `ast\|sem\|ir\|ir-verified\|optimized\|sir` with `-O0/-O1`, reproducing the C reference streams byte-for-byte (M9). |
| 9 | Bootstrap | **Prototype complete (0.10).** The self-hosted driver compiles the whole compiler source (the manifest union) to SIR, and `suru sir-build` turns that SIR into an executable with no C front end. Three generations B0 (C seed) → B1 → B2 are produced; B0/B1/B2 SIR is byte-identical and B1/B2 executables are byte-identical, proving reproducible self-recompilation. The C/LLVM backend (`suru sir-build`) remains a dependency. |
| 10 | Backend (LLVM IR generation) | **Complete (0.11).** `compiler/selfhost/backend/llvm/` (9 units) is a SURU-written LLVM IR emitter consuming the verified `ir_mod_*` snapshot; the driver gains `--emit=llvm` for `.suru` and `.sir`. Every SIR 1 opcode is implemented; the 54-program corpus matches `suru build` at `-O0`/`-O1`; the compiler builds through the new backend from combined SIR, reproduces reference SIR, and `compiler-new --emit=llvm` reproduces the `.ll` it was built from (fixpoint). C bootstrap, C reference backend, LLVM tools, and C runtime remain dependencies. |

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

## Prerequisites added in 0.7

- Shared global storage across function calls, with a defined
  init-before-use trap.
- `repeat each` over Text with O(n) sequential traversal.
- O(1) cached Text length.
- Manifest-based, reproducible multi-file self-hosted builds.

## Prerequisites added in 0.8

- Modules: `use`, `share`, dotted references, and the module loader in the C
  reference compiler (`modules-spec-0.8.md`).
- `compiler/selfhost/semantic` prototype with a differential harness against
  the C analyzer (`scripts/check-selfhost-semantic.sh`).
- `compiler/selfhost/ir` prototype with a differential harness against
  `suru ir` (`scripts/check-selfhost-ir.sh`, `selfhost_ir` CTest).

## Prerequisites added in 0.9

- Process builtins: `argument_count`, `argument`, `fail_with`, `file_exists`
  (`spec-0.9.md`), enough for a SURU-written driver to read its command line,
  test paths, and exit with a status.
- Stage status/exit-code contract for the integrated pipeline
  (`docs/compiler/selfhost-pipeline-0.9.md`).
- The integrated driver (`compiler/selfhost/driver/main.suru`) with
  `--emit=ast|sem|ir|ir-verified|optimized|sir` and `-O0/-O1`, differentially
  checked against `c_parser_dump`, `c_semantic_dump`, and `suru ir`, plus the
  SIR 1 interchange format and `suru sir-build` backend handoff.

## Prerequisites added in 0.10

- Manifest concatenation bootstrap (`scripts/bootstrap-0.10.sh`): the
  canonical compiler source is the deterministic union of
  `compiler/selfhost/units.driver.manifest`, processed by B0/B1/B2.
- Cross-generation gates: B0==B1==B2 SIR byte equality, B1==B2 executable
  fixpoint, B1/B2 corpus differential, cross-run reproducibility
  (`scripts/check-bootstrap-0.10.sh`, CTest `bootstrap_0_10`).
- Memory evidence: leak-checked B1/B2 corpus passes and the sanitized C SIR
  adapter over the full B1 SIR.
- Bootstrap benchmark with a predictable-scaling gate
  (`scripts/bench-bootstrap-0.10.sh`, `reports/bench-bootstrap-0.10.md`).

## Prerequisites added in 0.11

- A SURU-written LLVM IR backend (`compiler/selfhost/backend/llvm/`) with full
  SIR 1 opcode coverage, driver `--emit=llvm` (`.suru` and `.sir`), and
  `scripts/build-llvm-backend.sh` orchestrating `opt`/`llc`/`cc`.
- Differential harness (`scripts/check-llvm-backend.sh`, CTest `llvm_backend`):
  54-program native equivalence at `-O0`/`-O1`, opt/llc validation,
  determinism, failure contracts, global/param shadowing regression.
- Self-build gate (`scripts/check-llvm-selfbuild.sh`, CTest
  `llvm_selfbuild`): compiler built through the SURU backend, SIR and driver
  differentials, second-generation `.ll` fixpoint, third-generation compiler,
  `build/backend/record.json`.
- Reliability harness (`scripts/check-llvm-reliability.sh`, CTest
  `llvm_reliability`): leak checks, sanitized C SIR adapter over combined SIR,
  failure paths, atomic output promotion.
- Benchmark (`scripts/bench-llvm-backend.sh`,
  `reports/bench-llvm-backend-0.11.md`) with a scaling gate and documented
  ~60x wall-clock regression versus the C reference backend.

## Prerequisites added in 0.12

- Runtime layering (`runtime/runtime_platform.{c,h}`,
  `runtime/runtime_internal.h`, `runtime/runtime_bridge.c`) with the C-only
  reference archive and a mixed archive built by
  `scripts/build-suru-runtime.sh` (`--emit=llvm-lib`, `opt`, `llc`, C layers
  with `SURU_RUNTIME_USE_SURU`).
- SURU-written runtime subset (`runtime/suru/text.suru`,
  `set_algebra.suru`): `suru_text_of_int`, `suru_text_of_bool`,
  `suru_text_join`, and Int/Bool/Text `suru_set_union`/`intersection`/
  `difference` behind the unchanged public `suru_*` ABI; C reference fallback
  for null/mismatched/non-migrated cases.
- Driver `--emit=llvm-lib` (declared functions only; rejects top-level entry
  statements and module globals); user function `main` mangled to `main.1`
  in both backends.
- Runtime differential/ownership tests (`runtime_inventory`,
  `runtime_values`, `runtime_differential`; `runtime_memory` green), runtime
  docs (`docs/runtime/*-0.12.md`).
- LLVM emission performance (~5x on combined compiler source, byte-identical
  `.ll`; `reports/bench-llvm-backend-0.12.md`).

## Prerequisites added in 0.13

- Expanded SURU runtime subset: `suru_text_at` (`suru_rt_text_at`, bridge
  prevalidation of the exact C success domain + fallback to
  `suru_ref_text_at`) and `suru_set_sorted` Int/Bool
  (`suru_rt_set_sorted_{int,bool}`, C fallback for Text/nested/null/non-set);
  18 `suru_rt_*` internal symbols, unchanged 84-symbol public ABI.
- Deferred with documented reasons: `suru_text_gather` (gather builtin
  lowers to the public symbol used by existing SURU units),
  `suru_map_sorted_keys` (per-value-kind typed Map specializations/generic
  primitive), Text/nested sorted views; structural equality kept C with exact
  semantics documented and tested.
- Runtime tests expanded (803-check value differential, 39-check differential
  harness over 11 C-backend + 12 LLVM-backend programs including Map
  sorted-keys Text/Int/Bool fixtures, sanitizer/bootstrap/failure contracts,
  fixed-seed randomized differential, deterministic mixed-archive rebuild).
- Runtime allocation performance: Text bytes inline after the object header
  (`text_alloc_raw`), combined SIR->LLVM emission 15,986 -> 15,120 ms, peak
  RSS 67,372 -> 57,500 KB, fixed-input `.ll` byte-identical
  (`docs/compiler/llvm-backend-performance-0.13.md`).

## 0.14 memory-safety foundation

- Formal memory-safety specification, ownership/borrow/lifetime model,
  invariants, unsafe-boundary audit and hybrid ADR added; RC+COW public ABI
  unchanged.
- SURU-written ownership verifier (`compiler/selfhost/ownership/`) and C
  parity verifier (`compiler/src/ir/ownership.c`) integrated before/after
  optimization; 10 invalid SIR ownership fixtures rejected with canonical
  classes, 2 valid fixtures and 54-program corpus accepted; C/SURU fixture
  agreement harness.
- Runtime null/kind checks, growth/alloc overflow guards, collection-kind
  mutation check and `SURU_RUNTIME_DEBUG` live-object registry; runtime
  safety/debug stress tests added. Borrowed checking is compiler-internal
  contract-overlay foundation; no source borrow syntax, SIR 1 or ABI change.

## 0.15 bounded memory foundation

- Bounded-memory architecture ADR establishes no general heap/GC strict path
  and four memory sources; legacy RC/COW retained as compatibility.
- Allocation-free List of Int vertical slice on bounded stack storage via C
  and SURU-written LLVM backend `--bounded`; bounded runtime archive with
  fixed-capacity try/strict ops and caller-region prototype; allocation
  wrappers/nm audits; provenance/escape slice verification C/SURU; verifier
  OOM fail-closed (C) / controlled failure (SURU). Static bounded source,
  Text/Map/Set/nested/regions source, full lifetime fixtures and SIR 2 are
  deferred/documented.

## 0.16 bounded expansion

- Bounded fixed-capacity List of Bool (canonical 0/1 i64 storage, invalid
  element validation, C/SURU backend parity) and bounded static Int/Bool
  globals (deterministic entry declaration-order init, direct LLVM storage,
  hold/vary rules); unified CLI stack-limit configuration; expanded
  provenance/lifetime/escape/global checks and C/SURU class parity with
  structured SURU diagnostics/OOM; extended allocation-wrapper/nm audits.
  Bounded Text/Map/Set/nested/regions source, full region side fixtures and
  SIR 2 remain deferred.

## 0.17 bounded Text

- Bounded Text in the strict slice: internal 40-byte descriptor
  (`{bytes, byte_len, scalar_len, capacity, kind}`; static literal/stack/view),
  static literal bytes/descriptors with dedup, local bindings/rebinding,
  immutable literal globals, scalar `length`/`at` views, `repeat each`
  iteration with skip/leave, bounded `show`, equality, capacity-inferred
  stack `join` and Int/Bool `text_of`, allocation-free runtime helpers and
  bounded error codes, Text provenance/lifetime/escape verification with
  C/SURU parity (kind tracking, self-referential capacity rejection, exact
  stack-limit boundaries, verifier OOM), C and SURU-written LLVM backend
  lowering, allocation audits and legacy-vs-bounded differential. Fixed a
  pre-existing SURU verifier dominance bug for unreachable predecessors
  (`leave repeat`). Text parameters/returns, Text collections, `read_text`,
  dynamic capacity growth, source regions, `char_code` on bounded Text and
  SIR 2 remain rejected/deferred; legacy 84-symbol runtime remains default.

## 0.18 bounded Text borrowing and CFG lifetimes

- Borrowed Text parameters (read-only descriptors) and conservative borrowed
  returns (static, parameter, parameter-derived view, nested verified call);
  callee-local stack returns/iteration views rejected `text-return-local`.
- CFG provenance/lifetime dataflow (reachable blocks, origin sets, iteration
  scope, maybe-uninitialized joins, loop regions) replacing the ordered
  single-pass analysis; module-level Text return-origin summaries with
  recursive fixed point (`text-recursive-summary-unknown`), module-qualified
  calls; internal caller-owned out-descriptor ABI in both backends plus
  allocation-free `suru_bounded_text_copy`.
- Diagnostics `text-borrow-invalid`, `text-borrow-escape`,
  `text-lifetime-conflict`, `text-summary-unknown`; C/SURU parity for
  verifiers and backends; fixtures/harness section 15.
- Deferred: Text collections, borrowed Text into collections/globals, `join`
  with unknown-bound borrowed operands, `char_code`/`gather`/`read` on
  borrowed Text, source regions/borrow syntax, owned stack returns, SIR 2.

## 0.20 bounded Maps and Sets of primitives

- Fixed-capacity local `Map of Int to Int/Bool` and `Set of Int/Bool`: dense
  insertion-order storage (`16+cap*16` / `16+cap*8`), literals/empties,
  length/contains/get/insert/replace/remove/add/discard/key_at/at, iteration,
  unordered equality, Set union/intersection/difference and sorted.
- Single-identity CFG ownership/provenance with snapshot freeze during
  iteration (mutation rejected `storage-escape`), local-only escape rules,
  static capacity inference, allocation-free `bounded_coll` runtime with
  duplicate/missing map key error codes (19/20); C and SURU verifier/runtime/
  backend parity.
- Rejected/deferred: Map/Set params/returns/globals/nesting/Text forms,
  `map.sorted_keys`, user copy/alias, source regions, dynamic growth, SIR 2.

## 0.19 bounded List of Text

- Fixed-capacity local `List of Text`: 16-byte header + inline 40-byte
  descriptors (`16 + cap*40`), construction/empty list/length/at (descriptor
  copy)/append/replace/remove/iteration/equality; allocation-free
  `bounded_list_text` runtime and strict full descriptor validation.
- Per-list conservative element-origin CFG tracking (list identity =
  `list.make` dest temp) with list value states, snapshot iteration scope,
  loop-reused local Text rejection and strict/fixpoint split in C and SURU
  verifiers; C/SURU LLVM backend parity.
- Rejected/deferred: List of Text params/returns/globals/nesting/Map/Set,
  user list copy/alias, iteration-view insertion, loop-reused local insertion,
  Text collections, source regions, dynamic growth, SIR 2.

## 0.21 bounded `map.sorted_keys` and collection provenance

- Bounded `map.sorted_keys` on scalar Maps: fresh bounded `List of Int` with
  source-Map capacity, ascending insertion-sort runtime try/strict helpers,
  C/SURU verifier capacity/fresh-result checks and C/SURU LLVM backend
  lowering; source Map preserved; unsupported/unknown/alias cases reuse
  existing rejection classes.
- Explicit collection identity provenance (absent/present/maybe/unknown, up
  to 8 path-exclusive alternatives, joins, all-alternative consumers,
  overflow -> unknown) in C and SURU; exact per-index `List of Text` origins
  (cap 64; constant replace/remove/append; conservative fallback and
  preserved `list.at` checks).
- Canonical structured diagnostic details (`class`, `function`, `line`, `op`,
  `variable`, `-` unavailable) with C `--diagnostics=structured` and SURU
  driver structured parity; default output unchanged; internal self-hosted IR
  line metadata with canonical rendering/SIR 1 unchanged.
- Deferred: Map/Set params/returns/globals/nesting/Text forms, mutation during
  iteration, dynamic growth, hashed lookup, SIR 2.


## Next step

Stages 1-10 are complete at prototype/implementation level: the compiler source
is processed by the SURU front/middle end to SIR, the SURU-written LLVM backend
turns SIR into LLVM IR, and a compiler built through that backend reproduces
its own `.ll` and reference SIR. 0.13 extends the SURU-written runtime subset
(Text `at`, Int/Bool sorted set views), documents exact structural equality and
deferred runtime operations, and reduces Text allocation overhead. 0.14 adds
the formal memory-safety model and ownership-verification foundations. 0.15-
0.17 build the opt-in allocation-free bounded slice (fixed-capacity List of
Int/Bool on stack, static Int/Bool globals, bounded Text descriptors/views/
stack `join`/`text_of`) with C/SURU verifier parity and no legacy runtime in
strict binaries; 0.18 adds borrowed Text parameters and CFG lifetime
verification, 0.19 adds fixed-capacity local List of Text, and 0.20 adds
fixed-capacity local primitive Map/Set (dense `16+cap*16`/`16+cap*8` storage,
single-identity CFG ownership with snapshot freeze, `bounded_coll` runtime)
with C/SURU parity; 0.21 adds bounded `map.sorted_keys`, explicit collection
provenance alternatives, exact List-of-Text origins and canonical structured
diagnostics detail. Map/Set params/returns/globals/nesting/Text forms and
bounded List of Text params/returns/globals/nesting,
source regions and SIR 2 remain future work.
Remaining dependencies are the C bootstrap compiler (trust anchor), the C
reference backend, LLVM 21 tools, the host linker, and the C runtime
core/platform (including deferred/non-migrated runtime functions). A fully
C-free compiler or runtime is future work; performance parity with the C
backend is still deferred.

