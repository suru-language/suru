# Changelog

All notable changes to SURU will be documented in this file.

## [0.21.0] - 2026-12-31

- Bounded `map.sorted_keys` for strict `--bounded` `Map of Int to Int/Bool`:
  fresh bounded `List of Int` with source-Map capacity and
  `16 + cap*8` frame charge; source Map preserved; allocation-free
  `suru_bounded_map_try_sorted_keys` / `suru_bounded_map_sorted_keys`
  (insertion sort, validate-before-write); C/SURU verifier capacity/fresh
  result checks and C/SURU LLVM backend lowering; expanded
  `map_sorted_keys` fixture, rejection fixtures, runtime tests.
- Explicit collection provenance states (absent/present/maybe/unknown) with
  up to 8 path-exclusive alternatives in C (`BndVal`) and SURU
  (`P@`/`M@`/`U` tokens); joins union alternatives, overflow degrades to
  unknown; reads/mutations/freeze/equality check all alternatives;
  path-exclusive branch/loop identities accepted, aliases/conflicts rejected.
- Exact per-index `List of Text` element origins (cap 64) with constant
  replace/remove/append updates, index-by-index joins for matching static
  lengths and conservative whole-list fallback; existing `list.at` escape
  checks preserved; C/SURU parity fixtures.
- Canonical structured diagnostics detail (`class`, `function`, `line`, `op`,
  `variable` with `-` unavailable and control-char sanitization); C
  `--diagnostics=structured` for `build`/`run`, SURU driver structured mode;
  C/SURU identical detail lines for same fixture/source; default messages,
  classes and exit codes unchanged; internal self-hosted IR line metadata
  with canonical IR/SIR rendering unchanged.
- Docs/decisions/inventory/benchmark (`spec-0.21.md`, `features-0.21.md`,
  safety/compiler/runtime 0.21 docs, ADR, `runtime-inventory-0.21.md`,
  `scripts/bench-bounded-map-set-0.21.sh`), fixtures/harness 0.21 additions,
  README/AGENTS/roadmap updates.

## [0.20.0] - 2026-12-30

### Added

- Fixed-capacity local primitive `Map of Int to Int/Bool` and `Set of
  Int/Bool` in strict `--bounded` mode with existing source syntax and no
  IR/SIR 1 change:
  - dense insertion-order storage: Map 16-byte `{length, capacity}` header +
    `capacity` i64 key/value pairs (`16 + cap*16` bytes, backends
    `i64[2 + cap*2]`); Set 16-byte header + `capacity` i64 elements
    (`16 + cap*8` bytes, backends `i64[2 + cap]`); capacity
    `max(8, literal count)` / 8 for typed empties, limit 1,048,576; linear
    lookup and shift-left removal (no hashing, no heap);
  - operations: `map{...}`, `set{...}`, `empty Map`/`empty Set`, `length`,
    `contains`, `get`, `insert`, `replace`, `remove`, `add`, `discard`,
    `key_at`, `at`, `repeat each` (Map keys/Set elements with skip/leave),
    unordered `is`/`differs from` equality, Set `union`/`intersection`/
    `difference` (result capacities `capA+capB`/`min`/`capA`) and Set
    `sorted` (ascending Int/Bool list, capacity = source capacity);
    `map.sorted_keys` deferred (`bounded-unsupported`);
  - new allocation-free internal runtime `runtime/bounded/bounded_coll.{c,h}`
    (try/strict APIs; validate-before-write failure preservation; count-checked
    algebra/sorted; no malloc/calloc/realloc/free or legacy calls) and new
    bounded error codes 19 (`SURU_BND_ERR_MAP_DUPLICATE_KEY`, `duplicate map
    key`) / 20 (`SURU_BND_ERR_MAP_MISSING_KEY`, `map key missing`) in
    `bounded_runtime.h` and `process_boundary.c`;
  - verifier (C `compiler/src/ir/bounded.c`, SURU
    `compiler/selfhost/ownership/{borrowing,escapes,lifetimes}.suru`):
    single-identity state per temp/slot (`BndCVal` / `@<id>`) with
    absent/present/maybe states, identity merges at joins (mismatched live
    ids -> `unknown-storage`), static capacity inference for make/algebra/
    sorted, dedicated frame charges, snapshot freeze during `repeat each`
    (`mutation of a Map/Set during iteration is forbidden`,
    `storage-escape`), read/equality provenance checks, and local-only escape
    rules (params/globals/nesting/Text forms `bounded-unsupported`, returns
    and copy/alias `storage-escape`);
  - C reference and SURU-written LLVM backends implement the full subset with
    entry-block i64 arrays, static result-capacity pre-scan, bounded runtime
    calls, no legacy Map/Set/retain/release symbols, and deterministic LLVM at
    `-O0`/`-O1`; legacy LLVM output unchanged.

### Tests

- `bounded_runtime` expanded from 180 to 255 checks (Map/Set init, len,
  lookups, mutations, duplicate/missing-key errors, capacity exhaustion,
  boolean canonicality, algebra/sorted output-capacity failures, unordered
  equality, invalid headers, failure preservation).
- New valid fixtures `map_literal`, `map_mutate`, `map_eq`, `map_bool`,
  `set_literal`, `set_mutate`, `set_algebra`, `set_sorted`, `set_eq`,
  `set_bool`, `set_iter_mutate_after`; rejection fixtures `map_param`,
  `map_return`, `map_global`, `map_text_key`, `map_text_value`,
  `map_bool_key`, `map_nested`, `map_alias`, `set_alias`, `set_nested_list`,
  `map_sorted_keys`, `map_iter_mutate`, `set_iter_mutate`; runtime-failure
  fixtures `map_dup_key`, `map_get_missing`, `map_replace_missing`.
- `scripts/check-bounded-memory.sh` section 17 covers C/SURU output and
  rejection-class parity at `-O0`/`-O1`, legacy differential, wrappers/`nm`
  audits, runtime failure message parity, exact stack-limit boundaries
  (`map_literal` 144/143, `set_literal` 80/79, `set_algebra` 464/463,
  `set_sorted` 320/319, `set_eq` 400/399) and verifier OOM fail-closed on both
  pipelines.
- Release: annotated `v0.20.0` tag on `a9d4e6e` (warning-free build); tagged
  baseline `scripts/test-v0200-baseline.sh` 49/49 green in 2949.73 s, v0.19.0
  baseline re-run 49/49 green in 1241.64 s.

## [0.19.0] - 2026-12-28

### Added

- Fixed-capacity local `List of Text` in strict `--bounded` mode with existing
  source syntax and no IR/SIR 1 change:
  - inline storage layout: 16-byte `{length, capacity}` header followed by
    40-byte `SuruBoundedText` descriptors (align 8), total `16 + cap*40`
    bytes; capacity `max(8, element_count)` for literals / 8 for typed empty
    lists, limit 1,048,576;
  - operations: `list{...}`, `empty List of Text`, `length`, checked `at`
    (copies selected descriptor into a caller-owned slot, +40 frame bytes),
    `append`, `replace`, `remove` (shift + clear vacated slot + length
    update), `repeat each` (including skip/leave), and structural equality
    (`is`/`differs from`) for bounded List of Text;
  - new allocation-free internal runtime `runtime/bounded/bounded_list_text.{c,h}`
    (try/strict init/len/at/append/replace/remove/equal; failure preserves
    prior contents/length; no malloc/calloc/realloc/free or legacy calls) and
    `suru_bounded_text_try_validate_full`/strict wrapper (strict UTF-8 scan +
    scalar-length agreement) in `bounded_text.{c,h}`; existing bounded error
    codes reused;
  - CFG element-origin tracking in C (`compiler/src/ir/bounded.c`) and SURU
    (`compiler/selfhost/ownership/borrowing.suru`): list identity = `list.make`
    dest temp; conservative per-list origin union updated by construction/
    append/replace, preserved by remove, unioned at joins; list value states
    (`@<id>`) with absent/present/maybe/unknown; `at` inherits the union and
    is iteration-scoped when its operand is a compiler snapshot load; a
    forgiving compute-only fixpoint followed by a strict validation pass
    avoids provisional loop-state false failures;
  - lifetime/escape rules: List of Text is local to one function; parameters/
    returns/globals/nesting/Map/Set/user copy-alias rejected; borrowed
    parameters, parameter-derived views and straight-line local stack
    `join`/`text_of` elements allowed; iteration-scoped views and loop-reused
    local Text constructions rejected `storage-escape`; extracted-element
    returns governed by 0.18 borrowed-return origin rules (`text-return-local`
    when local/iteration origins possible, `unknown-storage` when unknown);
  - C reference and SURU-written LLVM backends implement the full subset
    including List of Text equality via `suru_bounded_list_text_equal` (no
    `suru_equal_ref`/legacy release), descriptor-slot allocation for `at`,
    and exact frame accounting; legacy LLVM output unchanged.
- Converted 0.18 fixtures: `unsupported_text.suru` and
  `text_borrow_list.suru` now valid (`1`).

### Tests

- `bounded_runtime` expanded to 180 checks (layout static asserts, full
  descriptor validation, init/at/append/append-exhaustion/replace/remove
  including vacated-slot clearing and failure preservation, equality across
  lengths/contents/UTF-8/different backing origins, invalid headers/descriptors).
- New valid fixtures `text_list_empty`, `text_list_literal`,
  `text_list_global_elem`, `text_list_mutate`, `text_list_iterate`,
  `text_list_eq`, `text_list_local_elem`, `text_list_param_elem`,
  `text_list_cfg`, `text_list_iter_call`, `text_list_capacity_exact`.
- New invalid fixtures `text_list_iter_escape` (`storage-escape`),
  `text_list_return_local`/`text_list_return_mix` (`text-return-local`),
  `text_list_return_type` (`storage-escape`), `text_list_param`/
  `text_list_global`/`text_list_nested` (`bounded-unsupported`),
  `text_list_alias`/`text_list_local_loop` (`storage-escape`), plus runtime
  failures `text_list_index_bad` and `text_list_capacity_bad`.
- `scripts/check-bounded-memory.sh` section 16 covers C/SURU output and
  rejection-class parity at `-O0`/`-O1`, legacy differential, wrappers/`nm`
  audits, runtime failure message parity, exact stack-limit boundaries
  (`text_list_empty` 336/335, `text_list_literal`/`text_list_mutate`
  496/495) and verifier OOM fail-closed; `bounded_programs` timeout raised to
  1200 s.

## [0.18.0] - 2026-12-27

### Added

- Interprocedural bounded `Text` borrowing in strict `--bounded` mode with no
  source syntax change:
  - Text function parameters are borrowed read-only descriptor pointers; the
    caller owns backing storage; callees may `length`, `at` views, `repeat
    each`, `show`, equality, pass values to verified Text functions, copy
    descriptors locally and derive views; non-Text reference signatures remain
    rejected;
  - conservative borrowed Text returns: static literal storage, parameters,
    parameter-derived views and nested verified call results are accepted;
    callee-local `join`/`text_of` backing, iteration-scoped views and unknown
    origins reject `text-return-local`;
  - CFG-based provenance/lifetime dataflow replacing the ordered single-pass
    Text kind analysis: reachable CFG only, finite backing origins
    (`static`/`parameter(i)`/local), iteration scope tag, descriptor-location
    tracking, origin-union joins, maybe-uninitialized join tracking with
    load rejection (`text-lifetime-conflict`), loop regions, early exits and
    reachable-predecessor rules;
  - compiler-internal per-module function summaries over return origins with
    deterministic monotone iteration and finite recursive fixed point;
    non-convergence or empty Text-return origins reject
    `text-recursive-summary-unknown`; missing/unverified Text callee summaries
    reject `text-summary-unknown`;
  - cross-module qualified Text function calls via the existing module loader;
  - internal caller-owned Text return ABI: hidden trailing descriptor pointer
    plus `void` LLVM return; callee copies descriptor via the new
    allocation-free `suru_bounded_text_try_copy`/`suru_bounded_text_copy`
    runtime helper; both C and SURU LLVM backends implement the convention;
  - new diagnostics `text-borrow-invalid`, `text-return-local`,
    `text-borrow-escape`, `text-lifetime-conflict`, `text-summary-unknown`,
    `text-recursive-summary-unknown` alongside preserved classes.

### Preserved / compatibility

- SIR 1 unchanged (bounded SIR input still rejected); public runtime ABI 0.5
  (84 symbols) unchanged; default legacy RC/COW execution and legacy LLVM
  output unchanged; 0.17 bounded Text/Int/Bool/global behavior and history
  preserved; `join` with an unknown-bound borrowed operand remains rejected
  `text-capacity-unknown` (documented fixed-capacity limitation);
  `fail_with` remains rejected in bounded mode.

### Tests

- `bounded_runtime` extended to 129 checks (descriptor copy helper including
  invalid/null/self cases).
- New valid fixtures: `text_param_multi`, `text_param_iterate`,
  `text_param_view_arg`, `text_return_view_of_param`, `text_return_view_nested`,
  `text_return_branch`, `text_return_global_lit`, `text_param_rebind`,
  `text_cfg_branch_slot`, `text_loop_reassign`, `text_loop_view`,
  `text_early_return`, `text_recursive_param`, `text_branch_scope`, and
  `tests/bounded/modules/{textmod,text_module_call}.suru`.
- New invalid fixtures: `text_return_local_join`, `text_return_local_of`,
  `text_return_view_of_local`, `text_call_local_escape` (`text-return-local`),
  `text_join_param` (`text-capacity-unknown`), `text_recursive_unbounded`
  (`text-recursive-summary-unknown`), `text_borrow_list`
  (`text-borrow-escape`), `text_param_charcode` (`text-borrow-invalid`);
  0.17 fixtures that became valid (`text_param`, `text_call_param_order`,
  `text_call_ret_order`, `text_return`, `text_view_escape`) are now valid
  parity fixtures.
- `scripts/check-bounded-memory.sh` section 15 covers C/SURU output parity and
  rejection-class parity at `-O0`/`-O1`, legacy differential, wrappers and
  `nm` audits, module-qualified calls, stack-limit boundary `text_return`
  (40 accepted / 39 rejected) and Text verifier OOM fail-closed
  (`text_param_multi`); `bounded_programs` timeout raised to 600 s.

## [0.17.0] - 2026-12-26

### Added

- Bounded `Text` in the strict `--bounded` slice, using a compiler-internal
  40-byte descriptor `{bytes, byte_len, scalar_len, capacity, kind}`
  (1=static literal, 2=stack-owned, 3=view; align 8) with no SIR 1 change
  and no public 84-symbol runtime ABI change:
  - static read-only literal bytes and descriptors emitted once per distinct
    literal (deterministic dedup), strict compile-time UTF-8 validation
    (`invalid-utf8-literal` in the C verifier; SURU lexer rejects non-UTF-8
    source);
  - local immutable/mutable Text bindings and literal/join rebinding;
    immutable module-level `hold` Text globals initialized from literals;
    mutable Text globals rejected;
  - Unicode scalar `length` (distinct from byte length), scalar `at` views,
    `repeat each` iteration (including `skip`/`leave`), bounded `show` (exact
    bytes + newline), byte-length equality, two-operand `join`, and Int/Bool
    `text_of` into compiler-capacity-inferred stack buffers (view max 4,
    Int 20, Bool 5, checked overflow);
  - allocation-free runtime `runtime/bounded/bounded_text.{c,h}` with
    `try_*`/strict APIs and new bounded errors 14..18
    (`SURU_BND_ERR_TEXT_INDEX`, `TEXT_BUFFER_EXHAUSTED`, `INVALID_UTF8`,
    `INVALID_TEXT`, `TEXT_CAPACITY_OVERFLOW`), and allocation-free
    `suru_bounded_show_text` in the bounded platform boundary.
- Bounded Text provenance/lifetime/escape verification in the C verifier
  (`compiler/src/ir/bounded.c`) and SURU verifier
  (`compiler/selfhost/ownership/{storage,lifetimes,escapes}.suru`): Text
  kinds static/stack/view/iter, unknown fails closed (`unknown-storage`),
  iteration-view retention rejected (`storage-escape`), Text param/return/
  collection escapes rejected, self-referential `join` growth rejected
  (`text-capacity-unknown`), stack-frame accounting against the shared
  `--bounded-stack-limit` with exact C/SURU boundary parity, Text verifier
  OOM fail-closed.
- C reference and SURU-written LLVM backends lower the bounded Text subset
  (new `compiler/selfhost/backend/llvm/text.suru` capacity prepass; runtime
  declarations/descriptor constants/instruction, show/equality and Text
  collection lowering); strict binaries link only the bounded runtime archive
  with no legacy Text/runtime symbols.
- Fixed a pre-existing SURU verifier dominance bug (unreachable predecessors
  wrongly invalidated dominance), which rejected `leave repeat` loops; now
  matches the C verifier for both bounded and legacy programs.
- Fixed optimizer interaction on bounded Text: `-O1` constant propagation
  inlines `const.text` into `IR_BINOP` A operands, which previously made
  valid Text equality (`is`/`differs from`) fail with `unknown-storage` at
  `-O1`. The C and SURU bounded verifiers now accept the inline literal
  operand and the C backend materializes it via the bounded static literal
  path (not the legacy Text constructor).
- Fixed SURU/C call-verification parity: the SURU bounded call branch now
  checks the callee's parameter/return signatures and classifies reference
  parameters/returns/arguments as `bounded-unsupported` like C, so rejection
  classes no longer depend on function declaration order.
- Fixed ownership verification of optimized `leave repeat` loops: a join
  that merges an owned path with an absent path into a block that releases
  the slot before any use now joins to owned (matching the unoptimized
  loop-region rule). Applied to both the C and SURU ownership verifiers.
- Fixed a compiler-host leak in the C backend: bounded static literal
  descriptor state (`btext_lits`) is now freed on every backend teardown
  path.

### Tests

- `bounded_runtime` expanded with 124 bounded Text unit checks (descriptor
  validation, multibyte UTF-8, scalar/byte length, `at`, iteration walk,
  invalid UTF-8/boundaries, equality, `join` capacity/exhaustion, `text_of`
  Int/Bool extremes and capacity failure).
- `tests/bounded/programs/` bounded Text fixtures (literals, length, index,
  iteration, iteration control, join, text_of, equality, rebinding, global,
  join chain, indexing failure, unsupported List of Text, Text param/return/
  view/iteration escape, self-referential join growth, caller-before-callee
  param/return order); `unsupported_text` updated from a now-valid literal to
  a rejected List of Text.
- `scripts/check-bounded-memory.sh` section 14: C/SURU output parity over 11
  valid Text fixtures at `-O0` and `-O1` (including allocation wrappers,
  legacy-symbol audit, `opt`/`llc`/native run), allocation wrappers and `nm`
  legacy-symbol audits,
  static literal dedup/deterministic emit, runtime failure parity,
  compile-time rejection class parity, exact stack-limit boundaries,
  legacy-vs-bounded output differential, plus bounded Text verifier OOM
  injection coverage.

## [0.16.0] - 2026-12-25

### Added

- Bounded fixed-capacity `List of Bool` in the strict slice: bounded runtime
  `suru_bounded_list_bool_{try_init,try_len,try_at,try_replace,try_append,
  try_remove,init,len,at,replace,append,remove}` with canonical 0/1 i64
  element representation, `SURU_BND_ERR_INVALID_ELEMENT` validation, shared
  header/capacity/bounds infrastructure, and C + SURU-written LLVM backend
  lowering (zext/trunc, same `max(8,N)` capacity/frame policy, no heap).
- Bounded static global scalar storage for Int/Bool (`hold` immutable, `vary`
  mutable): deterministic declaration-order initialization in entry before
  calls/global access, direct LLVM static globals (Int i64 align8 = 8 bytes,
  Bool i1 align1 = 1 byte), bounded load/init/store without legacy
  `suru_global_uninitialized` guards/runtime or heap, source-level
  type/initializer/order/immutability validation.
- Unified stack-limit configuration: default 1 MiB and CLI
  `--bounded-stack-limit=<bytes>` on C `suru build/run` and selfhost driver;
  same validation (`invalid-stack-limit`, 1..1073741824, overflow/non-digit
  rejection), exact-limit acceptance, limit-1 rejection `stack-limit-exceeded`
  in both pipelines; C-only env override removed.
- Expanded provenance/lifetime/escape verification for Bool lists, static
  globals and branches/loops/early paths; new classes
  `invalid-global-init`, `storage-order-violation`, `invalid-global-store`,
  `use-of-uninitialized`, `verification-oom`; side metadata stays internal,
  SIR 1 unchanged; C/SURU rejection class parity tests and structured SURU
  diagnostics option (`--diagnostics=structured`) preserving default
  `verify_failure` stage line.
- SURU verifier allocation-failure OOM mode (`SURU_VERIFIER_MODE=1`) emits
  structured `verification-oom` and exits non-zero with no accepted output;
  C verifier checked allocations/injection retained for new paths.
- Tests/scripts extended: Bool runtime unit tests; `bounded_programs` now
  covers Bool slice/capacity, bounded globals, allocation wrappers and nm
  legacy-symbol audits for C/SURU backends, C/SURU rejection class parity,
  stack-limit exact/invalid cases, C OOM loop, SURU structured OOM; new
  programs under `tests/bounded/programs/`.
- Documentation: `docs/language/{spec,features}-0.16.md`,
  `docs/safety/{bounded-memory,storage-provenance,
  automatic-lifetime-verification,static-storage,stack-storage,
  fixed-capacity-collections,allocation-free-guarantees}-0.16.md`,
  `docs/compiler/{bounded-ownership-verifier,bounded-backend-contract}-0.16.md`,
  `docs/runtime/{bounded-collections,bounded-global-storage}-0.16.md`,
  ADR, inventory 0.16, final report, benchmark report,
  `scripts/test-v0160-baseline.sh`.

### Changed

- Version `0.16.0`; runtime inventory gate points to 0.16; bounded runtime
  archive remains malloc-free; legacy default path/ABI/SIR 1 unchanged.

### Notes

- Only local fixed-capacity List of Int/Bool and static Int/Bool globals are
  allocation-free in strict mode; Text/Map/Set/nested/Text literals/region
  source values remain deferred/rejected; no SIR 2.
- Full region/child-lifetime side fixture suite and full interprocedural
  borrow inference remain partial/deferred; documented honestly.
- Annotated tag `v0.16.0` created; `scripts/test-v0160-baseline.sh` green
  from the tag (49/49, 897.70 s).

## [0.15.0] - 2026-12-25

### Added

- Bounded-memory architecture ADR
  (`docs/decisions/2026-12-25_suru-0.15-bounded-memory-architecture.md`):
  no general heap/GC in the strict model, four memory sources (static,
  bounded stack, fixed-capacity, caller-supplied region), transitional legacy
  compatibility boundary.
- Malloc-free bounded runtime (`runtime/bounded/bounded_runtime.{c,h}`,
  `runtime/platform/{process_boundary,allocation_boundary,alloc_wrap}.c`):
  checked arithmetic/alignment helpers, caller region init/alloc/reset/
  destroy/validation, fixed-capacity List of Int init/len/at/replace/append/
  remove with try (preserving data on failure) and strict generated-code
  wrappers, allocation-free Int/Bool output, link-time allocation wrappers.
- First allocation-free vertical slice: local fixed-capacity `List of Int`
  on stack with `--bounded` in C `suru build`/`run` and SURU selfhost driver
  `--emit=llvm --bounded` (SIR 1 bounded input rejected); capacity policy
  prototype `max(8, literal count)`; bounds/capacity checks; no legacy
  allocator calls in strict executables; bounded archive/link separation.
- Compiler provenance/escape/oOM hardening: C `ir_bounded_verify` plus SURU
  ownership modules `storage.suru`, `lifetimes.suru`, `regions.suru`,
  `escapes.suru`; storage provenance slice validation, stack frame accounting,
  local-list escape/return/global/nested/call rejection, validation in both
  `ir_verify`/`verify_module`; C ownership verifier checked allocation
  wrappers + `SURU_VERIFY_FAIL_ALLOC_AFTER` injection and `verification-oom`;
  SURU verifier controlled allocation failure via runtime env hook.
- Tests: `bounded_runtime` (ASan/UBSan storage/capacity/region/list tests),
  `bounded_programs` (C + SURU backend slice, capacity exhaustion, bounds,
  escape/unsupported rejection, allocation wrapper audit, nm legacy-symbol
  audit, C verifier OOM loop, SURU OOM controlled failure);
  `tests/bounded/programs/*.suru`.
- Documentation: `docs/language/{spec,features}-0.15.md`,
  `docs/safety/{bounded-memory-architecture,storage-classes,
  automatic-lifetime-inference,region-lifecycle,capacity-and-exhaustion}-0.15.md`,
  `docs/compiler/{ownership-region-verifier,storage-provenance,
  escape-analysis,bounded-memory-ir}-0.15.md`,
  `docs/runtime/{bounded-runtime,legacy-runtime-transition,allocation-audit,
  bounded-memory-testing}-0.15.md`, runtime inventory 0.15, final report,
  `scripts/test-v0150-baseline.sh`.

### Changed

- 0.15 version in `compiler/src/main.c`; runtime inventory gate points to
  0.15; ownership verifier retains 0.14 behavior and adds fail-closed
  allocation handling; optimizer/legacy runtime behavior unchanged.

### Notes

- First slice only: bounded Text/Map/Set/nested collections/global static
  values/region values in source, user-facing capacity/region API, and full
  SIR 2/provenance serialization are deferred/documented. Static/stack
  classes documented; fixed-capacity/region prototype implemented.
- SURU verifier allocation failure uses controlled runtime_error nonzero exit
  (no acceptance); detailed C `verification-oom` class on C path.
- Legacy 84-symbol RC/COW runtime remains default and available; bounded
  executables link only the bounded archive and pass allocation-probe audits.
- Annotated `v0.15.0` tag created; `scripts/test-v0150-baseline.sh` green
  from the tag (49/49 tests, 933.96 s).

## [0.14.0] - 2026-12-24

### Added

- Formal memory-safety specification and model:
  `docs/safety/{memory-safety-specification,ownership-model,
  borrowing-and-lifetimes,memory-safety-invariants,unsafe-boundaries,
  runtime-memory-model}-0.14.md`, `docs/decisions/2026-12-24_suru-0.14-memory-safety-architecture.md`
  (A–E comparison, hybrid RC+COW + static ownership verification selected),
  `docs/language/{spec,features}-0.14.md`.
- SURU-written ownership verifier (`compiler/selfhost/ownership/{model,classify,
  control_flow,driver}.suru`) and C parity verifier
  (`compiler/src/ir/ownership.c`, `ir_ownership_verify[_with_contracts]`)
  integrated after structural/type checks in `verify_function`/`ir_verify`,
  running before and after optimization; backends require verified IR.
- Ownership states/joins/loops/function/collection/global/return cleanup
  rules; compiler-internal borrowed parameter/return contract overlays;
  canonical ownership error classes; optimizer releases folded dead reference
  temps via hidden slot store/release.
- Shared ownership fixtures: 2 valid + 10 invalid SIR fixtures under
  `tests/ownership/`, `contracts.txt`, `ownership_expected.txt`; C/SURU
  agreement harness `scripts/check-ownership-verify.sh` (CTest
  `ownership_verify`) requiring identical canonical classes.
- Runtime safety validation: Text/collection null/kind checks, gather/join/
  fail_with/file_exists checks, `suru_prepare_mutation` collection-kind check,
  signed growth overflow guards; diagnostic-only `SURU_RUNTIME_DEBUG`
  live-object registry.
- `tests/runtime/test_runtime_safety.c` (CTest `runtime_safety` ASan+UBSan,
  `runtime_debug` with `SURU_RUNTIME_DEBUG`) covering large Text/collections,
  COW/nested values, repeated execution, allocation failure, invalid access,
  re-init/shutdown, debug dead-object detection.
- `docs/compiler/{ownership-verifier,ownership-ir-contract,
  ownership-performance}-0.14.md`, `docs/runtime/{memory-lifecycle,
  memory-safety-testing,runtime-inventory}-0.14.md`,
  `scripts/test-v0140-baseline.sh`.

### Changed

- C ownership verifier uses dense per-function slot/temp state arrays with
  last-use temp pruning and precomputed slot/global/origin tables, keeping
  combined compiler-source `suru ir` near 1.2 s (vs ~39 s before
  optimization). SURU ownership uses in-place state updates and global join
  normalization; selfhost verification remains near its 0.13 baseline.
- Runtime public ABI remains interface 0.5 with 84 declarations; runtime
  units/migration set unchanged; SIR 1 and source syntax unchanged.

### Notes

- Structural equality, migration ownership and deferred runtime operations
  remain as in 0.13 (no cycle support/equality semantics change).
- Borrowing is compiler-internal contract-overlay/foundation only; no source
  borrow/move syntax. SURU harness records canonical class; detailed
  diagnostics are C-side.
- Not claimed: complete memory safety, formal proof, C-free runtime/compiler,
  full Rust-style borrow checking, universal C runtime safety, or cycle
  support. Direct C API cyclic graphs remain outside the supported model.
- Annotated tag `v0.14.0` created; `scripts/test-v0140-baseline.sh` green
  from the tag (47/47 tests, 653.48 s).

## [0.13.0] - 2026-12-24

### Added

- Migrated `suru_text_at` (Text code-point access) behind the unchanged
  public ABI: `runtime/suru/text.suru` adds `suru_rt_text_at`; the bridge
  prevalidates null/kind/negative/UTF-8-through-target/range and falls back
  to `suru_ref_text_at` with original `file,line` for exact diagnostics.
- Migrated `suru_set_sorted` for `Set of Int` and `Set of Bool`:
  `runtime/suru/set_algebra.suru` adds `suru_rt_set_sorted_int` (insertion
  sort) and `suru_rt_set_sorted_bool` (false before true); Text sets and
  non-orderable/nested kinds fall back to `suru_ref_set_sorted`.
- `docs/decisions/2026-12-24_suru-0.13-runtime-decisions.md` (D1-D12),
  `docs/runtime/runtime-{inventory,migration,architecture,ownership,bridge,
  abi-compatibility,testing,failure-injection}-0.13.md`,
  `docs/language/spec-0.13.md`, `features-0.13.md`,
  `docs/compiler/llvm-backend-performance-0.13.md`,
  `docs/compiler/compiler-dependencies-0.13.md`.
- `scripts/build-suru-runtime.sh`: invoke the driver from its scratch
  directory with a fixed relative input name (`runtime.suru`), so the emitted
  LLVM diagnostic filename no longer embeds the random build directory; two
  independent mixed-runtime builds now emit byte-identical LLVM IR and
  archives. `scripts/check-runtime-differential.sh` gates this deterministic
  rebuild (39 checks now, including map sorted-keys Text/Int/Bool fixtures).
- Expanded `tests/runtime/test_runtime_values.c` to 803 checks (C-only vs
  mixed byte-identical) covering Text `at`, sorted Int/Bool sets, fallback
  paths, structural equality edge cases, allocation failure points, and a
  fixed-seed randomized differential loop; `scripts/check-runtime-differential.sh`
  now runs 39 checks (11 C-backend and 12 LLVM-backend program fixtures,
  sanitized layers, bootstrap direct link, failure contracts).
- `scripts/test-v0130-baseline.sh`; updated `scripts/bench-llvm-backend.sh`
  and `reports/bench-llvm-backend-0.13.md` with four input categories and
  documented gprof method.

### Changed

- `runtime/suru_runtime.c`: Text objects store NUL-terminated bytes inline
  after the `SuruObject` header (`text_alloc_raw`), halving Text
  allocation/free calls (`text_new` and `suru_text_gather`); `suru_release`
  frees one block. Public ABI, ownership, and emitted LLVM IR are unchanged.
- Combined compiler-source SIR->LLVM emission measured 15,986 -> 15,120 ms
  (~1.06x) on the same host, driver peak RSS 67,372 -> 57,500 KB, scaling
  gate PASS; fixed-input emitted `.ll` verified byte-identical.
- `scripts/build-suru-runtime.sh` expects 18 `suru_rt_*` symbols and
  documents the new text/list primitives; public ABI gate excludes internal
  `suru_rt_*`/`suru_ref_*` and reports 84 public symbols;
  `scripts/check-runtime-inventory.sh` points at the 0.13 inventory and
  expects `suru_text_at`/`suru_set_sorted` migrated.
- `runtime/runtime_internal.h` declares `suru_ref_text_at` and
  `suru_ref_set_sorted`.

### Notes

- Structural equality (`suru_equal_int/bool/ref`) remains C reference in
  0.13 with exact semantics documented and tested (both NULL equal through
  identity fast path, null/kind mismatch false, raw Text bytes, ordered List,
  unordered Set/Map, nested structural recursion, no cycles constructible).
- Deferred with explicit reasons: `suru_text_gather` (existing SURU units use
  the `gather` builtin which lowers to the public symbol), `suru_map_sorted_keys`
  (typed Map value-kind specializations/generic primitive), Text/nested set
  sorted views.
- No language surface or SIR 1 changes; public runtime ABI remains interface
  0.5, 84 declarations. C bootstrap compiler, C reference backend, LLVM 21
  tools, host linker, and non-migrated C runtime/core remain dependencies.
- Annotated tag `v0.13.0` created; `scripts/test-v0130-baseline.sh` green
  from the tag (44/44 tests).

## [0.12.0] - 2026-12-23

### Added

- Runtime layering (`runtime/runtime_platform.{c,h}`,
  `runtime/runtime_internal.h`, `runtime/runtime_bridge.c`) with a C-only
  reference archive (`build/runtime/libsuru-runtime.a`) and a mixed archive
  (`build/runtime/libsuru-runtime-mixed.a`) combining C core/platform, the
  C bridge built with `SURU_RUNTIME_USE_SURU`, and a SURU-written runtime
  object compiled by the SURU LLVM backend.
- SURU runtime units `runtime/suru/text.suru` and
  `runtime/suru/set_algebra.suru` (manifest `runtime/suru/units.manifest`)
  implementing migrated `suru_rt_text_of_int`, `suru_rt_text_of_bool`,
  `suru_rt_text_join`, and typed `suru_rt_set_{union,intersection,difference}_
  {int,bool,text}`.
- `scripts/build-suru-runtime.sh`: deterministic manifest concatenation,
  `--emit=llvm-lib` -> `opt -passes=verify` -> `llc` -> C layer objects,
  expected `suru_rt_*` symbols, documented-primitive allowlist, public
  `suru_*` ABI equality gate against the C-only archive, atomic archive
  promotion, `--ll`, `--out`, `-O0/-O1`, `--c-only`, `--sanitize-c`.
- Driver `--emit=llvm-lib` for `.suru` input: declared functions only, no
  `main`/`_suru_entry` and no runtime entry preamble; rejects entry
  statements (`library_has_entry_statements`) and globals
  (`library_has_globals`) with exit 1.
- Compiler runtime archive selection (`SURU_RUNTIME_ARCHIVE` env override;
  else mixed archive if readable; else C-only archive); self-host/bootstrap
  scripts pin the C-only archive.
- `tests/runtime/test_runtime_values.c` (59 checks) + CTest `runtime_values`
  (ASan+UBSan+leak), `scripts/check-runtime-inventory.sh` + CTest
  `runtime_inventory` (6 checks), `scripts/check-runtime-differential.sh` +
  CTest `runtime_differential` (30 checks: C-only vs mixed value test, C and
  LLVM backend program differentials, runtime-error fixtures, sanitizer
  variant, bootstrap direct link, `--emit=llvm-lib`/runtime-build failure
  contracts).
- Runtime docs: `docs/runtime/runtime-inventory-0.12.md`,
  `runtime-architecture-0.12.md`, `runtime-abi-0.12.md`,
  `memory-ownership-0.12.md`, `platform-interface-0.12.md`,
  `runtime-bootstrap-0.12.md`, `runtime-migration-0.12.md`,
  `runtime-differential-testing-0.12.md`; `docs/language/spec-0.12.md`,
  `features-0.12.md`, `docs/compiler/llvm-backend-performance-0.12.md`,
  `docs/compiler/compiler-dependencies-0.12.md`,
  `docs/decisions/2026-12-23_suru-0.12-runtime-decisions.md`,
  `scripts/test-v0120-baseline.sh`.

### Changed

- Migrated selected Text constructors/join and typed Int/Bool/Text set
  algebra from C to SURU behind the unchanged public `suru_*` ABI; the
  bridge retains borrowed reference inputs on the SURU path only and falls
  back to `suru_ref_*` for null/mismatched/non-migrated cases.
- `runtime/suru_runtime.c` map insertion now inserts buckets incrementally
  (`map_buckets_ensure`/`map_insert_v`) instead of rebuilding the map on
  every insert; `map_rebuild` remains for remove/clone paths.
- LLVM backend emission performance: buffered per-function emission avoids
  growing-list COW aliasing; combined SIR->LLVM emission dropped from the
  recorded 0.11 figure of 79.2 s to ~15.9 s (~5x) with byte-identical `.ll`;
  benchmark written to `reports/bench-llvm-backend-0.12.md`, scaling gate
  PASS.
- A user-declared function named `main` is emitted as `main.1` by both the C
  reference backend and the SURU LLVM backend so it cannot collide with the
  native entry symbol `main`.

### Notes

- No language surface changes; `spec-0.11.md` and earlier remain in force.
- The public runtime ABI is unchanged (84 public declarations, interface
  version 0.5); C-only and mixed archives export the same public symbol set.
- Still C/LLVM-backed: C bootstrap compiler, C reference backend, LLVM 21
  tools, host linker, and the C runtime core/platform (all non-migrated
  runtime functions). No full-self-hosting claim.

## [0.11.0] - 2026-12-23

### Added

- SURU-written LLVM IR backend (`compiler/selfhost/backend/llvm/`, 9 units):
  consumes the verified `ir_mod_*` snapshot and emits LLVM textual IR;
  complete SIR 1 opcode coverage with C-backend type mapping, runtime ABI,
  ownership, globals/guards, and default terminators
  (`docs/compiler/backend-llvm-ir-generation-0.11.md`).
- Driver `--emit=llvm` for both `.suru` and `.sir` inputs, `-O0`/`-O1`, with
  the stage failure contract (`cannot-read`/`invalid_sir`/`invalid_source`/
  `semantic_failure` -> exit 1, `verify_failure` -> exit 3, usage -> exit 2).
- `scripts/build-llvm-backend.sh`: `.ll` -> `opt -passes=verify` -> `llc` ->
  `cc` with a private temp dir and atomic promotion of the output/`.ll`.
- `scripts/check-llvm-backend.sh` (CTest `llvm_backend`): 54-program corpus
  native differential at `-O0`/`-O1` (108/108 equivalent, `:LINE:`-normalized
  stderr, leak-checked new binaries), `.ll` opt/llc validation, emission
  determinism (`.suru` == `.sir`, double emit), malformed-SIR and
  unverifiable-SIR rejection, missing-input contract, and a global/param
  slot-shadowing regression.
- `scripts/check-llvm-selfbuild.sh` (CTest `llvm_selfbuild`): builds
  `compiler-new` through the LLVM backend from combined SIR; `compiler-new`
  reproduces reference SIR and passes `--emit=ast|sem|ir|sir` differentials
  against `c_parser_dump`/`c_semantic_dump`/`suru ir`/reference driver;
  second-generation `--emit=llvm` is byte-identical (fixpoint); third
  generation matches; leak-free; writes `build/backend/record.json`.
- `scripts/check-llvm-reliability.sh` (CTest `llvm_reliability`): leak-free
  driver runs over the corpus and combined source, repeated invocations,
  leak-checked LLVM-built executable, sanitized C SIR adapter over combined
  SIR, failure-path classes, and atomic output preservation.
- `scripts/bench-llvm-backend.sh` + `reports/bench-llvm-backend-0.11.md`:
  stage timings, peak RSS, C-reference comparison, and synthetic scaling
  gate; documents the ~60x wall-clock regression (LLVM IR generation in
  SURU dominates).
- Docs: `docs/language/spec-0.11.md`, `features-0.11.md`,
  `docs/compiler/backend-{architecture,llvm-ir-generation,type-mapping,
  runtime-abi,bootstrap,differential-testing,dependencies}-0.11.md`,
  `docs/decisions/2026-12-22_suru-0.11-llvm-backend-decisions.md`, roadmap
  backend stage.
- Fix: `llvm_global_name_of` no longer treats an unindexed parameter/local
  slot as a module global when its plain name matches one (`arg`, `file`,
  `level`, ...). This alias caused same-named parameters to overwrite
  `@g_<name>` without releasing the old value (the LLVM-built compiler's
  2-allocation shutdown leak) and miscompiled shadowing (`show` saw `null`).

### Notes

- No language surface changes; `spec-0.10.md` and earlier remain in force.
- Still C/LLVM-backed: C bootstrap compiler, C reference backend
  (`suru sir-build`), LLVM 21 tools (`opt`, `llc`), host linker, C runtime.
  No full-self-hosting claim.

## [0.10.0] - 2026-12-20

### Added

- Reproducible bootstrap (`docs/language/spec-0.10.md`): the self-hosted
  driver compiles the whole compiler source to canonical SIR and
  `suru sir-build` turns that SIR into an executable with no C front end.
  Three generations B0 (C seed) -> B1 -> B2 are produced; B0/B1/B2 SIR is
  byte-identical and B1/B2 executables are byte-identical.
- `scripts/bootstrap-0.10.sh`: deterministic manifest concatenation, B0 -> B1
  -> B2, cross-generation SIR gate, B1==B2 executable fixpoint, corpus
  differential, `-O1` evidence verified against `suru ir --optimized`,
  candidate artifacts promoted only after every gate, and
  `build/bootstrap/record.json` (revisions, LLVM/toolchain identity, digests,
  `stage_handoff` provenance).
- `scripts/check-bootstrap-0.10.sh` (CTest `bootstrap_0_10`): two-run
  reproducibility, executable fixpoint, record fields, corpus differential,
  manifest validation (missing/duplicate units), failure recovery, invalid
  source, invalid SIR, repeated invocations, leak check, and the sanitized
  C SIR adapter over the full B1 SIR; 35 checks with two runs.
- `scripts/bench-bootstrap-0.10.sh` + `reports/bench-bootstrap-0.10.md`:
  bootstrap stage timings and a predictable-scaling gate.
- Compiler fixes surfaced by self-compilation: parenthesized nested-invoke
  argument depth reset (parser), scope-stacked locals for shadowing (IR),
  module-global registration for nested entry/loop globals (IR), prefix-aware
  element types (IR), statement-level call result temps and types (IR), and
  left-to-right argument materialization for builtins and list indexing (IR).
- `docs/compiler/bootstrap-{architecture,procedure,manifest,verification}
  -0.10.md`, `docs/compiler/compiler-dependencies-0.10.md`,
  `docs/decisions/2026-12-20_suru-0.10-bootstrap-decisions.md`.

## [0.9.0] - 2026-12-20

### Added

- Process builtins: `argument_count`, `argument i`, `fail_with code, message`,
  and `file_exists path` (`spec-0.9.md`). The runtime records `argc`/`argv` at
  startup, the native entry wrapper becomes `int main(int argc, char **argv)`,
  and the canonical IR gains `args.count`, `args.arg`, `fail_with`, and
  `file.exists` ops with verifier rules and effectful optimizer classification.
- Self-hosted lexer/parser/semantic/IR support for the process builtins,
  with differential fixtures on the shared corpora.
- Self-hosted pipeline stage status contract and exit-code table
  (`compiler/selfhost/semantic/error_state.suru`,
  `docs/compiler/selfhost-pipeline-0.9.md`).
- SIR 1 interchange: a versioned, field-oriented, line-oriented text format
  carrying a whole IR module (globals, typed instructions, escaped payloads).
  Self-hosted writer (`compiler/selfhost/sir/writer.suru`) and readers
  (SURU `reader.suru` + C `compiler/src/sir/sir.c`). New CLI: `suru sir-dump`
  (read -> verify -> dump), `suru sir-verify` (print `OK`/`ERR <class>`), and
  `suru sir-build` (read -> verify -> optimize -> verify -> backend -> link,
  never touching the C front end). `docs/ir/sir-interchange-1.md`,
  `scripts/check-selfhost-sir.sh` (CTest `selfhost_sir`: 54-program round-trip
  + C-read equivalence + emit determinism, 15 malformed fixtures rejected) and
  `scripts/check-selfhost-native.sh` (CTest `selfhost_native`: every corpus
  program builds from SIR at `-O0`/`-O1` and behaves identically to
  `suru build`). SIR deliberately omits source `line` numbers, so SIR-built
  runtime diagnostics report line 0; the native gate normalises the location
  prefix.
- Pipeline determinism harness (`scripts/check-selfhost-pipeline.sh`, CTest
  `selfhost_pipeline`): every `--emit` mode of the integrated driver
  (ast/sem/ir/ir-verified/optimized/sir) is byte-identical across repeated
  runs over the shared corpora.
- Sanitized C SIR adapter/verifier target (`tests/selfhost/c_sir_sanitized.c`,
  CTest `sir_sanitized`): ASan+UBSan over the checked-in valid + invalid SIR
  fixtures; this surfaced and fixed a real leak in `ir_free` (the module
  globals table and its `slot`/`name` strings were never freed).
- Performance benchmark (`scripts/bench-selfhost.sh`): generates a synthetic
  N-function program, records counts and best-of-3 stage timings into
  `reports/bench-selfhost-0.9.md`, with a predictable-scaling gate.
- Integrated self-hosted driver (`compiler/selfhost/driver/main.suru`): one
  entry file runs the whole pipeline (real module load -> semantic -> IR ->
  verify -> optimize -> verify) and emits any artifact via
  `--emit=ast|sem|ir|ir-verified|optimized|sir` with `-O0/-O1`. Differential
  modes reproduce the C reference stream byte-for-byte (`c_parser_dump`,
  `c_semantic_dump`, `suru ir`); the `sir` mode is the production handoff with
  `fail_with` stage exit codes. `scripts/check-selfhost-driver.sh` (CTest
  `selfhost_driver`) checks every mode over the shared corpora plus
  determinism.

### Changed

- `fail_with` in a value position is classified as `nothing_value` (C semantic
  diagnostic text `fail_with does not return a value`).

## [0.8.0] - 2026-12-18

### Added

- Modules and imports: `use <stem>`, `share` on top-level `weave`/`hold`/`vary`,
  qualified `module.name` references, dependency-ordered loading with
  import-once semantics, cycle detection, and private-by-default visibility
  (`modules-spec-0.8.md`).
- Entry files are opened exactly as given on the command line; module
  resolution is relative to the importing file.
- Self-hosted semantic analyzer prototype (`compiler/selfhost/semantic`) with
  a differential harness against the C analyzer
  (`scripts/check-selfhost-semantic.sh`); it resolves `use`/`share` modules
  over a corpus-supplied registry and matches the C analyzer's records.
- The self-hosted lexer and parser cover the 0.8 module grammar (`use`,
  `share`, `.`), with module fixture coverage in the differential corpora.
- Self-hosted IR construction prototype (`compiler/selfhost/ir`) with a
  differential harness against `suru ir` (`scripts/check-selfhost-ir.sh`,
  `selfhost_ir` CTest). It emits canonical IR byte-identical to the C
  reference over all 53 valid corpus programs (every `examples/` program,
  every valid `tests/programs/valid/` program, and the IR/module fixtures),
  including typed functions, globals, `repeat while`/`repeat each`, `choose`,
  builtins, collection mutation, module resolution (`use`/`share`), and
  scope-exact ownership releases for `give`, `leave`/`skip`, function end,
  entry end, hidden loop slots, and reference parameters.

### Fixed

- Dotted module references in the self-hosted parser now match the C
  reference AST ordering (functions before body statements).
- Self-hosted analyzer no longer reports `undefined_function` for the
  mutating collection builtins (`append`, `insert`, `replace`, `remove`,
  `add`, `discard`).
- Self-hosted IR prototype matches the C reference's entry-first global slot
  allocation, raw (unescaped) `const.text` dumping, and scope-exact release
  ordering (including `give` from nested loops and reference parameters).

## [0.7.0] - 2026-12-15

### Added

- Shared global storage: top-level `hold`/`vary` bindings now have one
  program-wide storage slot visible to every function, with defined
  init-before-use trapping and release at shutdown.
- Sequential Text iteration: `repeat each` over Text yields one Unicode code
  point per step in O(n) total.
- O(1) cached Text `length`.
- Self-hosted parser prototype (`compiler/selfhost/parser`) covering the full
  0.6 grammar with a documented parallel-array AST, plus a canonical AST
  differential harness against the C parser.
- Manifest-based, reproducible multi-file self-hosted builds
  (`compiler/selfhost/units.manifest`, `scripts/build-selfhost.sh`).
- `scripts/test-v060-baseline.sh`, `scripts/check-selfhost-parser.sh`, and
  `scripts/check-text-scaling.sh`.

### Fixed

- Top-level mutable bindings were lowered to per-function stack slots, so
  functions read garbage scalars and null collections; they now share storage.
- Map removal leaked its key temporary.
- `repeat each` loop variables leaked on `leave`/`skip`/normal exit.

## [0.6.0] - 2026-12-14

### Added

- Set algebra: `invoke union`, `invoke intersection`, and
  `invoke difference`, each returning a new set with deterministic order.
- Text access and construction: `invoke at using text, i` (one code point),
  `invoke gather using list-of-text` (single-allocation assembly), and
  `invoke read_text using path` (UTF-8 validated file input).
- Sorted views: `invoke sorted using set` and `invoke sorted_keys using map`,
  ordered `Int` < `Bool` < `Text`; nested values are rejected.
- `-O1` folds `length` of literal Text/collection literals and constant set
  algebra over literal sets.
- Self-hosted lexer prototype (`compiler/selfhost/lexer`) with a differential
  harness against the C lexer; the prototype is compiled by the current
  compiler and matches the C token stream on the fixture corpus.
- `scripts/test-v050-baseline.sh`, `scripts/build-selfhost.sh`, and
  `scripts/check-selfhost-lexer.sh`.

### Fixed

- Text literals now treat escaped braces `text{\{}` / `text{\}}` as content
  rather than nesting delimiters.
- A function that falls off the end now releases its reference locals, fixing a
  leak in functions returning by fall-through.

### Changed

- `union`, `intersection`, `difference`, `gather`, `read_text`, `sorted`, and
  `sorted_keys` are reserved words. `at` is also a builtin invocation name.
- Modules, a self-hosted parser, and sorted map values are deferred.

## [0.5.0] - 2026-12-14

### Added

- Sets: `set{...}`, `Set of T`, `empty Set of T`, `add`/`discard`/`contains`,
  insertion-order display, unordered structural equality.
- Nested collection types and values at arbitrary finite depth; nested `at`
  and map `get`; nested display and equality.
- Iteration over lists (elements), maps (keys, insertion order), and sets
  (elements) from a retained snapshot.
- Structural equality for collections via `is`/`differs from`: lists ordered,
  text content, maps/sets unordered.
- Dynamic immutable Text: `invoke join using ...`, `invoke text_of using v`,
  code-point `invoke length using text`; Text is reference-counted.
- Recursive interned type system (`compiler/include/suru/types.h`).
- 0.5 feature suite, native e2e cases, sanitizer set/nested/Text memory tests;
  `scripts/test-v040-baseline.sh`.

### Changed

- `add`, `discard`, `join`, `text_of` are reserved words in 0.5.
- Text values are runtime reference objects; literals allocate per evaluation.
- Equality on collections is now supported (was rejected in 0.4).

## [0.4.0] - 2026-12-13

### Added

- Typed empty collections: `empty List of Int|Text|Bool` and
  `empty Map of K to V`.
- Mutable lists: `invoke append using xs, v`, `invoke replace using xs, i, v`,
  `invoke remove using xs, i`; targets must be `vary` bindings.
- Maps: `map{k to v, ...}`, `Map of K to V`, `contains`, checked `get`,
  strict `insert`/`replace`/`remove`, insertion-order display, FNV-1a text
  key hashing with content equality.
- Reference counting with copy-on-write value semantics; deterministic
  reclamation at scope/iteration/return boundaries.
- Snapshot `repeat each` iteration: mutation during a loop detaches the live
  binding without changing what the loop visits.
- Runtime memory accounting, allocation-failure reporting, and
  `suru_runtime_init/shutdown`.
- ASan/UBSan memory test suite (`tests/runtime/`), 0.4 collection suite, and
  a v0.3.0 baseline harness.

### Changed

- `List of T`/`Map of K to V` element/key/value types are scalar only;
  nested collections are rejected (deferred to 0.5.0).

### Fixed

- Map objects zero-initialize their storage fields.
- Call lowering retains only collection-typed arguments.
- `repeat each` length now reads a fresh snapshot reference.
- Entry-function termination releases module globals before `ret`.

## [0.3.0] - 2026-12-12

### Added

- Immutable lists: `list{...}` literals for Int/Text/Bool, `List of T` types,
  `xs at i` zero-based checked indexing, `invoke length using xs`.
- `repeat each name in xs ... finish repeat` iteration, nested loops,
  `leave repeat` / `skip repeat` integration.
- Runtime list storage, display in SURU literal form, and defined bounds-error
  diagnostics with source location.
- IR list construction/access/length instructions; verifier checks for list
  types, SSA uniqueness, dominance, and call argument types.
- `-O0`/`-O1` equivalence harness extended to stdout, stderr, and exit status
  (including list and defined-runtime-error fixtures).
- `scripts/test-v020-baseline.sh`; the v0.1.0 baseline remains reproducible.

### Changed

- Nested invocation arguments: parenthesized nested calls are supported;
  an unparenthesized nested call followed by a comma is rejected with a hint
  (replaces the 0.2 greedy rule).
- `.gitignore` excludes generated extensionless example/test executables.

### Fixed

- Verifier operand-array overflow for list construction.
- DCE kept only call arguments alive; list-construction arguments now count.
- Dominance check orientation in the IR verifier.

### Deferred

- Mutable list elements, `append`/`remove`, maps/sets, nested collections,
  empty-list literal, collection comprehensions, and the features listed in
  the 0.3 specification section 13.

## [0.2.0] - 2026-12-11

### Changed (language revision)

- **Functions**: `weave` replaces `craft`; `finish weave` ends a function.
  `craft` is rejected with a migration hint (no silent alias).
- **Entry point**: top-level executable statements are the program body,
  executed in source order. There is no source-level `main`; `main` is an
  ordinary identifier. The compiler generates a private native entry symbol.
- **Parentheses**: `(expr)` grouping implemented (0.1 spec grammar gap).
- Top-level `hold`/`vary` are module globals, readable from functions and
  settable when declared `vary`.

### Added

- Typed function parameters: `weave f taking a as Int, b as Text gives Bool`.
- Return values: `gives Int|Text|Bool` and `give <expr>`; bare `give` in
  `Nothing` functions. Return-path analysis over `choose` arms and loops.
- Invocations in expression position with comma-separated arguments
  (greedy argument rule, decision D5); forward calls, direct and mutual
  recursion.
- `repeat while <Bool> ... finish repeat` loops, `leave repeat`,
  `skip repeat` (innermost loop; invalid outside loops).
- IR: typed functions, parameter/call/return instructions, loop
  condition/body/exit blocks with back-edges, `unreachable` terminator.
- IR verifier: signature/arity/operand/return-type checks, terminator and
  CFG validation.
- Optimizer (`compiler/src/optimizer/`): constant folding (wrapping
  arithmetic; never folds trapping div/mod cases), local constant
  propagation, dead code elimination, constant branch simplification,
  unreachable block removal. `-O0` (default) and `-O1`.
- CLI: `suru build [-o out] [-O0|-O1]`, `suru run [-O0|-O1]`,
  `suru ir --optimized`; invalid options exit 2.
- Tests: function suite, loop suite, optimizer suite with -O0/-O1
  equivalence harness, CLI suite; all 0.1 suites migrated to 0.2 syntax.
- `scripts/test-v010-baseline.sh` reproduces the v0.1.0 tag and runs its
  full suite (historical regression baseline).

## [0.1.0] - 2026-12-11

- Initial release: lexer, parser/AST, semantic analysis, SURU IR + verifier,
  LLVM 21 backend, minimal runtime, CLI (`version/tokens/check/ir/build/run`),
  full test suite. Tagged `v0.1.0`.
