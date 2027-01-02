# AGENTS.md

This file gives coding agents working context for the SURU project.

## Build

```bash
mkdir -p build && cd build && cmake -G Ninja .. && ninja
```

Run tests:

```bash
cd build && ctest --output-on-failure
```

Extra harnesses (also run by CTest):

```bash
./scripts/test-v010-baseline.sh      # builds the v0.1.0 tag and runs its suite
./scripts/check-opt-equivalence.sh   # -O0 vs -O1 over all valid fixtures
./scripts/check-cli.sh               # CLI forms and exit codes
```

## Project layout

- `compiler/` - the bootstrap C (C11) compiler.
  - `include/suru/*.h` - public headers (lexer, parser, ast, semantic, ir,
    optimizer, backend).
  - `src/lexer/`, `src/parser/`, `src/ast/`, `src/semantic/`, `src/ir/`,
    `src/optimizer/`, `src/backend/`, `src/diagnostics/`, `src/source/`.
- `runtime/` - minimal runtime linked into compiled programs.
- `tests/` - CTest suite. Unit tests under `tests/<component>/`, program
  fixtures under `tests/programs/{valid,invalid}/`.
- `docs/` - specification, architecture, optimizer, and decision records.

## Milestone status

- v0.1.0–v0.4.0: released and preserved; reproducible via
  `scripts/test-v0{10,20,30,40}-baseline.sh`.
- v0.5.0 M0 Baseline: done (0.4 tree green, baselines pass).
- M1 Spec: done (`spec-0.5.md`, `features-0.5.md`, decision records).
- M2 Recursive types: done (interned `SuruType`).
- M3 Runtime value model: done (tagged values, refcounted Text, nested
  ownership).
- M4 Nested collections + structural equality: done.
- M5 Sets: done.
- M6 Collection iteration: done (List/Map keys/Set).
- M7 Dynamic Text: done (`join`, `text_of`, code-point `length`).
- M8 Verifier/optimizer reliability: done (side-effect preservation,
  equivalence incl. runtime errors).
- M9 Docs/regression: done (full build/ctest, baselines, CLI, equivalence,
  sanitizer suite green).
- M10 Release: done (version 0.5.0, CHANGELOG dated, report written,
  annotated `v0.5.0` tag created).
- v0.6.0 M0 Baseline audit: done (`2026-12-14_suru-0.5-baseline-audit.md`).
- M1 Set algebra: done (`union`/`intersection`/`difference`).
- M2 Text construction: done (`at`, `gather`, `read_text`; List of Text).
- M3 Sorted views: done (`sorted`, `sorted_keys`; Int/Bool/Text).
- M4 Optimizer: done (length + constant set algebra folding).
- M5 Module design: done (design only, `modules-design-0.6.md`).
- M6 Self-hosted lexer: done (compiled, differential-tested).
- M7 Self-hosted parser: deferred (documented; not implemented).
- M8 Self-hosting roadmap: done (`self-hosting-roadmap.md`).
- M9 IR/runtime reliability: done (new ops verified and ownership-tested).
- M10 Testing: done (0.6 suite, e2e, selfhost, baselines).
- M11 Docs: done (spec/features/router/optimizer/selfhost updated).
- M12 Release: done (version 0.6.0, CHANGELOG dated, report written,
  annotated `v0.6.0` tag created).
- v0.7.0 M0 Baseline audit: done (`2026-12-14_suru-0.6-baseline-audit.md`;
  `scripts/test-v060-baseline.sh`).
- M1 Global storage design/model: done (program-scope slots, init trap,
  `2026-12-15_suru-0.7-decisions.md`).
- M2 Global storage implementation: done (IR global table + ops, native LLVM
  globals with initialized flags).
- M3 Global regression suite: done (`tests/compiler/test_globals.c`, 85 checks
  at `-O0` and `-O1`).
- M4 Efficient Text traversal: done (`repeat each` over Text, O(n); O(1)
  cached length; lexer migrated; scaling harness).
- M5-M7 Parser design/state/AST: done (`selfhost-parser.md`).
- M8 Multi-file organization: done (manifest build, duplicate checks,
  reproducibility check).
- M9-M11 Parser implementation/execution: done (`compiler/selfhost/parser`).
- M10 Differential parser tests: done (`selfhost_parser` CTest; byte-identical
  canonical AST records on the shared corpus).
- M12-M13 IR/runtime reliability and testing: done (full CTest green,
  sanitizer suite, `-O0`/`-O1` equivalence, v0.1-v0.6 baselines green).
- M14 Documentation: done (`spec-0.7.md`, `features-0.7.md`, decisions,
  `modules-design-0.7.md`, `selfhost-parser.md`, README/CHANGELOG).
- M15 Release: done (version 0.7.0, CHANGELOG dated, report written,
  annotated `v0.7.0` tag created).
- 0.8 Modules/imports: done (`use`/`share` grammar, scope-aware loader with
  cycle detection, duplicate/visibility checks, `modules-spec-0.8.md`,
  `features-0.8.md`, `tests/modules/test_modules.c`, 24 checks).
- 0.8 Self-hosted semantic analyzer: done (`compiler/selfhost/semantic`,
  `selfhost_semantic` CTest, byte-identical canonical records, including
  `use`/`share` module resolution over a corpus-supplied registry).
- 0.8 Self-hosted lexer/parser: done (lexer `use`/`share`/`.`; parser `use`,
  `share`, dotted references; module fixture corpus coverage).
- 0.8 Self-hosted IR construction: prototype complete for the shared corpus
  (`compiler/selfhost/ir`, `selfhost_ir` CTest,
  `scripts/check-selfhost-ir.sh`; byte-identical canonical IR for all 53 valid
  corpus programs, including module resolution via the self-hosted loader,
  entry-first global slot allocation, and scope-exact releases for
  `give`/`leave`/`skip`, function/entry end, hidden loop slots, and reference
  parameters). Remaining stage-4 work: IR slices for constructs not yet in the
  corpus and the semantic-to-IR handoff.
- 0.8.0 Release: done (version 0.8.0, CHANGELOG dated, final report written,
  annotated `v0.8.0` tag created).
- v0.9.0 M0 Baseline audit: done
  (`docs/decisions/2026-12-18_suru-0.8-baseline-audit.md`).
- v0.9.0 M1 Process builtins + stage contracts: done (`argument_count`,
  `argument`, `fail_with`, `file_exists` end to end in C and the self-hosted
  stages; `docs/language/spec-0.9.md`, `features-0.9.md`,
  `docs/decisions/2026-12-18_suru-0.9-argument-builtins.md`,
  `docs/compiler/selfhost-pipeline-0.9.md`).
- v0.9.0 M2 Module loading modes: done (directory-relative `--real` mode with
  defined loader error classes; corpus-registry mode retained for harnesses).
- v0.9.0 M3 Semantic-to-IR handoff: done (`compiler/selfhost/semantic/results.suru`
  store; lowering reads it instead of re-deriving types;
  `docs/compiler/selfhost-ir-contract-0.9.md`).
- v0.9.0 M4 Structured IR model + renderer: done (`ir_mod_*` snapshot,
  `instr_*` constructors, per-instruction type fields; canonical IR parity
  unchanged, `check-selfhost-ir.sh` 2 checks).
- v0.9.0 M5 SURU IR verifier: done (`compiler/selfhost/verify/`, canonical error
  classes, `scripts/check-selfhost-verify.sh`, CTest `selfhost_verify`: 54
  corpus programs accepted, 12 malformed fixtures rejected;
  `docs/compiler/selfhost-verifier-0.9.md`).
- v0.9.0 M6 SURU optimizer: done (`compiler/selfhost/optimizer/`, passes ported
  exactly, `scripts/check-selfhost-opt.sh`, CTest `selfhost_opt`: optimized IR
  byte-identical to `suru ir --optimized` over the 54-program corpus, `-O0`
  equals the unoptimized dump, deterministic;
  `docs/compiler/selfhost-optimizer-0.9.md`, `docs/compiler/ir-effects-0.9.md`).
- v0.9.0 M7 SIR 1 interchange: done (`compiler/selfhost/sir/` writer + reader,
  C reader `compiler/src/sir/sir.c` + `include/suru/sir.h`, `suru sir-dump` /
  `sir-verify` / `sir-build` CLI; field-oriented line format, escaped payloads,
  reader rejects only syntactic malformation and defers cross-reference errors
  to `ir_verify`; `docs/ir/sir-interchange-1.md`, `scripts/check-selfhost-sir.sh`,
  CTest `selfhost_sir`: 54-program round-trip + C-read equivalence
  (`suru sir-dump` == `suru ir` byte-for-byte) + emit determinism, 15 malformed
  fixtures rejected by both readers; SIR deliberately omits `line`, so
  SIR-built runtime diagnostics report `:0:` — the native gate normalises it).
- v0.9.0 M8 Backend adapter + native gate: done (`suru sir-build` reads SIR ->
  `ir_verify` -> `optimizer_run` -> `ir_verify` -> `backend_emit_object` -> link,
  never invoking the C front end; `scripts/check-selfhost-native.sh`, CTest
  `selfhost_native`: all 54 corpus programs build from SIR at `-O0` and `-O1`
  and behave identically to `suru build` (stdout/stderr/exit compared, line
  prefix normalised)).
- v0.9.0 M9 Integrated driver: done (`compiler/selfhost/driver/main.suru`,
  `units.driver.manifest` = union of stage libraries; one entry file with
  `--emit=ast|sem|ir|ir-verified|optimized|sir` and `-O0/-O1`; real module
  load -> semantic -> IR -> verify -> (O1) optimize -> verify -> emit.
  Differential modes reproduce the C reference stream byte-for-byte
  (`--emit=ast` == `c_parser_dump`, `--emit=sem` == `c_semantic_dump`,
  `--emit=ir`/`optimized` == `suru ir`[` --optimized`] over the 54-program
  corpus, `ir-verified` == `ir`, deterministic). The `sir` mode is the
  production handoff: diagnosed failures `fail_with` with stage exit codes
  (1 invalid_source/semantic_failure, 3 verify_failure, 2 usage) and a
  one-line class on stderr. `scripts/check-selfhost-driver.sh`, CTest
  `selfhost_driver`, `docs/compiler/selfhost-pipeline-0.9.md` CLI table).
- v0.9.0 M10 Differential + regression harnesses: done. Every self-hosted
  stage has a CTest harness that reports counts: `selfhost_lexer/parser/
  semantic/ir/real/verify/opt/sir/native/driver` plus
  `scripts/check-selfhost-pipeline.sh` (CTest `selfhost_pipeline`) proving all
  six `--emit` modes (ast/sem/ir/ir-verified/optimized/sir) are byte-identical
  across runs. `check-cli.sh` covers `sir-dump`/`sir-verify`/`sir-build`
  usage/exit codes. Verifier error classes stay the in-memory fixture
  differential (M5, `verify_expected.txt`) rather than a SIR class diff: the
  reader/verifier split means the SURU SIR reader already rejects the
  semantic-error fixtures. Baselines v0.1-v0.8 re-run green.
- v0.9.0 M11 Memory/sanitizers: done. `SURU_RUNTIME_LEAK_CHECK=1` over the
  driver's `--emit` modes on the corpora reports zero leaks; a sanitized C
  target (`tests/selfhost/c_sir_sanitized.c`, CTest `sir_sanitized`) runs the
  C SIR reader + verifier + optimizer under ASan+UBSan over the checked-in
  `tests/selfhost/sir_valid/*.sir` + `sir_invalid/*.sir` fixtures — this
  surfaced a real leak in `ir_free` (module globals were never freed), now
  fixed. Ownership/sanitizer notes in `docs/compiler/selfhost-pipeline-0.9.md`
  (§8-§9).
- v0.9.0 M12 Performance: done (`scripts/bench-selfhost.sh`): generates a
  synthetic N-function program, records counts (files/modules/functions/AST
  nodes/IR instrs) and best-of-3 stage timings (`--emit=ast|sem|ir|optimized|
  sir`) into   `reports/bench-selfhost-0.9.md`, with a predictable-scaling gate
  (2N <= 3.5x+100ms of N on `--emit=ir`).
- v0.9.0 M13 Documentation: done. `spec-0.9.md`, `features-0.9.md`,
  `selfhost-pipeline-0.9.md` (CLI/exit-code table, ownership, sanitizer notes),
  `selfhost-ir-contract/verifier/optimizer-0.9.md`, `ir-effects-0.9.md`,
  `docs/ir/sir-interchange-1.md`, and the self-hosting roadmap (stages 1-8
  prototype-complete, stage 9 bootstrap not started) all distinguish SURU vs C
  vs LLVM vs SIR and mark parity vs prototype vs deferred; no full-self-hosting
  claims.
- v0.9.0 M14 Release: done (version 0.9.0, CHANGELOG dated 2026-12-20, final
  report `reports/SURU-0.9.0-final-development-report.md`, annotated `v0.9.0`
  tag created after explicit approval, `scripts/test-v090-baseline.sh` green).
- v0.10.0 M0 Feasibility spike: done (self-compilation surfaced and fixed
  parser paren-depth reset, scope-stacked locals, nested-global registration,
  prefix-aware element types, statement-call result temps/types, and builtin/
  list-index argument materialization order; B0->B1->B2 produces byte-identical
  SIR, B1==B2 executable).
- v0.10.0 M1 Bootstrap script: done (`scripts/bootstrap-0.10.sh`: deterministic
  manifest concatenation, B0/B1/B2, cross-generation SIR gate, B1==B2
  executable fixpoint, `-O1` evidence verified against `suru ir --optimized`,
  corpus differential, candidates promoted only after every gate,
  `build/bootstrap/record.json` with digests and stage provenance).
- v0.10.0 M2 Harness: done (`scripts/check-bootstrap-0.10.sh`, CTest
  `bootstrap_0_10`: two-run reproducibility, B1==B2 executable fixpoint,
  record fields, corpus differential, leak check, manifest validation
  (missing/duplicate), failure recovery, invalid source, invalid SIR,
  repeated invocations, sanitized C SIR adapter over the full B1 SIR;
  35 checks with two runs / 31 in fast mode).
- v0.10.0 M3 Provenance / M4 Memory: done (`stage_handoff` in `record.json`;
  `SURU_RUNTIME_LEAK_CHECK=1` on B1/B2 corpus, 8/8 clean; repeated B1/B2
  invocations leak-free; `c_sir_sanitized --valid combined.b1.sir`
  ASan+UBSan+leak clean).
- v0.10.0 M5 Benchmark: done (`scripts/bench-bootstrap-0.10.sh`,
  `reports/bench-bootstrap-0.10.md`; stage timings, peak RSS, scaling gate,
  0.9.0 comparison).
- v0.10.0 M6 Docs: done (`spec-0.10.md`, `features-0.10.md`, bootstrap
  architecture/procedure/manifest/verification, compiler-dependencies,
  decisions, roadmap stage 9, CHANGELOG, AGENTS).
- v0.10.0 M7 Release prep: done (final report
  `reports/SURU_0.10.0_Final_Development_Report.md`,
  `scripts/test-v0100-baseline.sh`, version `0.10.0`, CHANGELOG dated
  2026-12-20, full CTest 38/38). Annotated `v0.10.0` tag created after
  explicit approval (`scripts/test-v0100-baseline.sh` green).
- v0.11 M0 LLVM baseline audit: done (self-compilation surfaces parser
  paren-depth reset, scope-stacked locals, nested-global registration,
  prefix-aware element types, statement-call result temps/types, and builtin/
  list-index argument materialization order; B0->B1->B2 produces byte-identical
  SIR, B1==B2 executable).
- v0.11 M1 LLVM backend basics: done (`compiler/selfhost/backend/llvm/`,
  types/writer/runtime_abi/collections/control_flow/misc/functions/instructions/
  backend, emit_llvm_suru/emit_llvm_sir entry points, `scripts/build-llvm-backend.sh`,
  83K-line LLVM IR emission verified).
- v0.11 M2 Self-hosted semantic analyzer: done (byte-identical canonical
  records on shared corpus including use/share module resolution).
- v0.11 M3 Self-hosted IR construction: done (prototype complete for shared
  corpus, entry-first global slot allocation, scope-exact releases).
- v0.11 M4 Self-build with LLVM backend: done (compiler-new (1st-gen LLVM)
  and compiler-new-2 (2nd-gen LLVM) built; third-generation self-hosting
  verified; `build/compiler/compiler-new-2 --emit=llvm` on combined.suru
  produces 84,042-line .ll verified by opt; all 11 selfhost CTests pass).
- v0.11 M4 leak fix: fixed the LLVM backend's `llvm_global_name_of`
  (writer.suru) treating an unindexed parameter/local slot whose plain name
  collides with a module global (e.g. `arg`, `file`, `level`) as that global
  (`@g_<name>`); globals must carry a `$index` suffix. This was the source of
  the LLVM-built compiler's 2-allocation shutdown leak (module global
  overwritten by a same-named parameter without release). Same-name
  shadowing now emits a local alloca like the C backend; regression added to
  `scripts/check-llvm-backend.sh`. LLVM-built compiler is leak-free
  on the full combined emit and corpus, emits byte-identical LLVM across
  generations, all 11 selfhost CTests pass.
- v0.11 M3 differential harness: done (`scripts/check-llvm-backend.sh`, CTest
  `llvm_backend`, 7 checks: 54 corpus programs x `-O0`/`-O1` = 108/108 native
  equivalent via SIR -> `--emit=llvm` -> llc -> cc with leak-checked new
  binaries; `.ll` opt-verify/llc/determinism (`.suru` == `.sir`, double emit);
  15 malformed SIR + unverifiable SIR + missing input contracts; global/param
  shadowing regression; `--emit=sir` regression).
- v0.11 M4 self-build gate: done (`scripts/check-llvm-selfbuild.sh`, CTest
  `llvm_selfbuild`, 8 checks: driver from manifest -> combined SIR ->
  `build-llvm-backend.sh` -> `compiler-new`; reproduces reference SIR on
  combined; `--emit=ast|sem|ir|sir` match `c_parser_dump`/`c_semantic_dump`/
  `suru ir`/driver; second-generation `.ll` byte-identical fixpoint;
  third-generation compiler matches; leak-free; writes
  `build/backend/record.json`).
- v0.11 M5 reliability: done (`scripts/check-llvm-reliability.sh`, CTest
  `llvm_reliability`, 21 checks: leak-free driver over corpus and combined
  source (`--emit=llvm`/`--emit=sir`), repeated invocations, leak-checked
  LLVM-built executable, `c_sir_sanitized --valid` over combined SIR, failure
  contracts (missing input, 15 malformed SIR, unsupported opcode, type/bad
  release/global/immutable/bad return/signature/terminator -> exit 3, invalid
  source/semantic failure -> exit 1), atomic output preservation/promotion).
- v0.11 M6 benchmark + docs: done (`scripts/bench-llvm-backend.sh`,
  `reports/bench-llvm-backend-0.11.md`: 80.6s LLVM path vs 1.33s C reference
  `sir-build` on combined, dominated by SURU LLVM emission; scaling gate
  PASS; `spec-0.11.md`, `features-0.11.md`, `docs/compiler/backend-*0.11*.md`,
  decisions record, roadmap, README, CHANGELOG).
- v0.11 M7 release prep: done (version 0.11.0, CHANGELOG dated 2026-12-23,
  final report `reports/SURU_0.11.0_Final_Development_Report.md`,
  `scripts/test-v0110-baseline.sh`, full CTest 41/41, baselines
  v0.1.0-v0.10.0 green, warning-free rebuild). Annotated `v0.11.0` tag
  created; `scripts/test-v0110-baseline.sh` green from the tag.
- v0.12 M0-M2 runtime layering/mixed archive/llvm-lib: done
  (`runtime/runtime_platform.{c,h}`, `runtime/runtime_internal.h`,
  `runtime/runtime_bridge.c`, C-only + mixed archives, archive selection in
  `compiler/src/main.c`, `--emit=llvm-lib` driven from
  `compiler/selfhost/driver/main.suru` + `backend.suru`,
  `runtime/suru/{text,set_algebra}.suru`, `scripts/build-suru-runtime.sh`,
  `scripts/check-runtime-inventory.sh`, `docs/runtime/runtime-inventory-0.12.md`).
- v0.12 M1 bridge + ownership: C reference bodies renamed `suru_ref_*`; bridge
  validates/falls back and retains borrowed reference inputs on the SURU path
  only; migrated set is `text_of_int`, `text_of_bool`, `text_join`, and
  `set_union`/`set_intersection`/`set_difference` for Int/Bool/Text element
  kinds (15 `suru_rt_*` symbols).
- v0.12 main-mangling fix: a user function named `main` is emitted as
  `main.1` by the C reference backend and the SURU LLVM backend (the native
  entry stays `main`), preventing `invalid redefinition of function 'main'`;
  `test_runtime_values.c` covers 59 checks; `check-runtime-differential.sh`
  passes 30 checks (value differential, C/LLVM program paths, sanitizer
  variant, bootstrap direct link, failure contracts).
- v0.12 M3 tests: `tests/CMakeLists.txt` registers `runtime_values`
  (sanitized), `runtime_inventory`, `runtime_differential`; `runtime_memory`
  stays green; `scripts/build-selfhost.sh` and harnesses pin the C-only
  archive via `SURU_RUNTIME_ARCHIVE`.
- v0.12 M4 performance: LLVM emitter keeps buffered `llvm_emit_function`
  (no growing-list COW clones); `runtime/suru_runtime.c` map insert uses
  incremental bucket insertion (`map_buckets_ensure`/`map_insert_v`); combined
  SIR->LLVM emission ~79.2 s (0.11 record) -> ~15.9 s (~5x) with
  byte-identical `.ll`; `scripts/bench-llvm-backend.sh` writes
  `reports/bench-llvm-backend-0.12.md`; scaling gate PASS.
- v0.12 M5 docs/release: done (`spec-0.12.md`, `features-0.12.md`,
  `docs/runtime/*-0.12.md`, `docs/compiler/{llvm-backend-performance,
  compiler-dependencies}-0.12.md`, 0.12 ADR, README/CHANGELOG/roadmap/AGENTS,
  `scripts/test-v0120-baseline.sh`, version `0.12.0`). Full CTest 44/44;
  baselines v0.1.0-v0.11.0 green). Annotated `v0.12.0` tag created;
  `scripts/test-v0120-baseline.sh` green from the tag.
- v0.13 M0 docs/decisions: done (0.13 ADR D1-D12,
  `spec-0.13.md`/`features-0.13.md`, runtime inventory/migration/architecture/
  ownership/bridge/ABI/testing/failure-injection 0.13 docs,
  `compiler-dependencies-0.13.md`).
- v0.13 M1-M2 runtime migrations: done (`suru_rt_text_at` in
  `runtime/suru/text.suru` with bridge validation/lazy-UTF-8 fallback to
  `suru_ref_text_at`; `suru_rt_set_sorted_{int,bool}` in
  `runtime/suru/set_algebra.suru` with bridge Int/Bool dispatch and C fallback
  for Text/nested/null/non-set; 18 `suru_rt_*` symbols, 84 public symbols).
  `suru_text_gather`, `suru_map_sorted_keys`, Text/nested sorted views deferred
  with explicit reasons; structural equality kept C with exact semantics
  documented/tested.
- v0.13 M3 tests: done (`test_runtime_values` 803 checks C-only vs mixed,
  including equality nesting/aliases/null/kind, failure injection, fixed-seed
  randomized differential; `check-runtime-differential.sh` 39 checks over 11
  C-backend and 12 LLVM-backend programs plus sanitizer layer, bootstrap
  direct link, failure contracts, and deterministic mixed-archive rebuild;
  `runtime_inventory` 6 checks). Fixed mixed-runtime reproducibility: the
  build script now invokes the driver with fixed relative input `runtime.suru`
  from its scratch directory, removing the random temp path from the emitted
  LLVM diagnostic filename so two builds produce byte-identical IR/archive.
- v0.13 M4 performance: gprof profile (perf unavailable) identified Text
  allocation churn; Text bytes stored inline after the object in
  `text_alloc_raw` (`suru_runtime.c`), reducing allocations/RSS;
  combined SIR->LLVM emission 15,986 -> 15,120 ms, peak RSS 67,372 -> 57,500
  KB, four-category benchmark and scaling gate PASS, fixed-input `.ll`
  byte-identical; `docs/compiler/llvm-backend-performance-0.13.md` and
  `reports/bench-llvm-backend-0.13.md`.
- v0.13 M5 docs/release prep: version `0.13.0`,
  `scripts/test-v0130-baseline.sh`, README/CHANGELOG/roadmap/AGENTS, final
  report `reports/SURU_0.13.0_Final_Development_Report.md`; full CTest 44/44
  (373.30 s), warning-free clean build, baselines v0.1.0-v0.12.0 re-run
  green. Annotated `v0.13.0` tag created; `scripts/test-v0130-baseline.sh`
  green from the tag (44/44).
- v0.14.0 memory-safety foundation: done. Formal safety/ownership/borrowing/
  invariants/unsafe-boundary docs + hybrid ADR; C + SURU ownership verifiers
  integrated in `ir_verify`/`verify_module` with CFG/loop/global/return/
  mutation rules and canonical classes; optimizer folded-temp cleanup;
  shared `tests/ownership` SIR fixtures (2 valid/10 invalid) with C/SURU
  agreement (CTest `ownership_verify`); runtime null/kind/overflow guards,
  `SURU_RUNTIME_DEBUG` registry, `runtime_safety`/`runtime_debug` tests;
  updated runtime inventory 0.14; `scripts/test-v0140-baseline.sh`; final
  report `reports/SURU_0.14.0_Final_Development_Report.md`; clean build
  0 warnings, full CTest 47/47 (710.93 s), historical tags v0.1.0-v0.13.0
  unchanged/preserved. Annotated   `v0.14.0` tag created;
  `scripts/test-v0140-baseline.sh` green from the tag (47/47, 653.48 s).
- v0.15.0 bounded memory architecture (prototype/slice): done. ADR +
  safety/compiler/runtime docs; malloc-free bounded runtime archive
  (`runtime/bounded/bounded_runtime.{c,h}`, `runtime/platform/*`), caller
  region prototype, fixed List of Int try/strict ops; C+SURU LLVM backend
  `--bounded` stack List of Int slice with capacity/bounds/escape checks and
  separate bounded link/archive; C `ir_bounded_verify` + SURU storage/
  lifetimes/regions/escapes modules; verifier OOM fail-closed C and
  controlled SURU failure; tests `bounded_runtime`, `bounded_programs`
  (`scripts/check-bounded-memory.sh`), allocation wrappers/nm audits; docs,
  inventory 0.15, report, `scripts/test-v0150-baseline.sh`; clean build 0
  warnings, full CTest 49/49 (656.48 s); legacy 0.14 runtime preserved as
  compatibility. Annotated `v0.15.0` tag created;
  `scripts/test-v0150-baseline.sh` green from the tag (49/49, 933.96 s).
- v0.16.0 bounded expansion: done. Bounded fixed-capacity List of Bool
  (canonical 0/1 i64 storage, invalid-element error, shared validation
  helpers, C/SURU backend lowering); bounded static Int/Bool globals
  (deterministic entry declaration-order init, direct LLVM globals, hold
  immutable/vary mutable, no legacy guards); unified
  `--bounded-stack-limit=<1..1GiB>` CLI/default 1MiB C+SURU; expanded
  provenance/lifetime/escape checks and class parity for bool/globals;
  structured SURU diagnostics option preserving default `verify_failure`;
  SURU `SURU_VERIFIER_MODE=1` structured verification-oom; extended
  allocation-wrapper/nm audits and programs/tests; 0.16 docs/inventory/
  benchmark/report and `scripts/test-v0160-baseline.sh`; clean build 0
  warnings, full CTest 49/49 (1106.51 s). Annotated `v0.16.0` tag created;
  `scripts/test-v0160-baseline.sh` green from tag (49/49, 897.70 s).
- v0.17.0 bounded Text: done. Internal 40-byte Text descriptor
  `{bytes, byte_len, scalar_len, capacity, kind}` (static literal/stack/view;
  explicit byte length, strict UTF-8 matching legacy); static literal bytes/
  descriptors deduped and compile-validated (`invalid-utf8-literal`);
  local bindings/rebinding and immutable literal globals (mutable Text globals
  rejected); scalar `length` vs byte length, scalar `at` views, `repeat each`
  with skip/leave, bounded `show`, equality, capacity-inferred stack `join`
  and Int/Bool `text_of`; allocation-free `runtime/bounded/bounded_text.{c,h}`
  with try/strict APIs and bounded errors 14..18 plus allocation-free
  `suru_bounded_show_text` in `runtime/platform/process_boundary.c`; Text
  provenance/lifetime/escape + capacity/frame inference in C
  `compiler/src/ir/bounded.c` and SURU `ownership/{storage,lifetimes,escapes}.
  suru` (kind tracking static/stack/view/iter, self-referential growth
  `text-capacity-unknown`, exact stack-limit boundaries, verifier OOM,
  rejection class parity); fixed generic SURU dominance for unreachable
  predecessors (`leave repeat`, matching C); review follow-up fixed
  optimizer-inlined Text literal equality at `-O1` in both verifiers and the
  C backend, SURU call callee-signature/class parity (caller-before-callee),
  optimized leave-loop ownership joins (released-before-use owned/absent
  merge) in both ownership verifiers, and C backend static-literal teardown
  leak; C + SURU-written LLVM backend
  lowering (`backend/llvm/text.suru`, `runtime_abi/writer/instructions/misc/
  collections/functions.suru`); `bounded_runtime` 124 checks; bounded Text
  fixtures (11 valid, `text_index_bad`, 8 rejection incl.
  `unsupported_text` and call-order variants); `check-bounded-memory.sh`
  section 14 (C/SURU parity at `-O0`/`-O1`, wrappers, nm audits,
  dedup/determinism, stack limits, legacy differential, Text verifier OOM);
  0.17 docs/safety/compiler/runtime/ADR/inventory/benchmark
  (`scripts/bench-bounded-text-0.17.sh`) and roadmap; clean build 0 warnings
  after fixes, full CTest 49/49 (tests 1-25 and 27-49 in one clean-build run;
  `bootstrap_0_10` re-run separately, 798.98 s); version `0.17.0`;
  `scripts/test-v0170-baseline.sh`. Annotated `v0.17.0` tag created only after
  explicit approval (baseline result recorded in the final report).
- v0.18.0 bounded Text borrowing: done. Borrowed read-only Text parameters
  (descriptor `ptr`), conservative borrowed returns (static literal,
  parameter, parameter-derived view, nested verified call; local
  `join`/`text_of` and iteration views rejected `text-return-local`), CFG
  provenance/lifetime dataflow (origins `static`/`parameter(i)`/local,
  iteration scope tag, descriptor location, maybe-uninitialized joins with
  load rejection `text-lifetime-conflict`, reachable-only joins, loop regions
  and unreachable predecessors) replacing ordered Text kind tracking in
  `compiler/src/ir/bounded.c` and new
  `compiler/selfhost/ownership/borrowing.suru` (all five manifests before
  `escapes.suru`); module-level Text return-origin summaries with monotone
  fixed point (`text-summary-unknown`, `text-recursive-summary-unknown`),
  module-qualified Text calls; diagnostics `text-borrow-invalid`,
  `text-borrow-escape`; internal ABI: borrowed descriptor params, hidden
  trailing caller out-descriptor + `void` return, allocation-free
  `suru_bounded_text_copy` (`bounded_runtime` 129 checks), C and SURU LLVM
  backends patched; fixtures for params/returns/CFG/recursion/module and
  invalid local-return/borrow/recursion cases; `check-bounded-memory.sh`
  section 15 (C/SURU parity at `-O0`/`-O1`, legacy differential, wrappers/nm
  audits, module calls, stack-limit boundary `text_return` 40/39, verifier
  OOM); 0.18 docs/safety/compiler/runtime/ADR/inventory/benchmark
  (`scripts/bench-bounded-text-0.18.sh`) and roadmap; clean build 0 warnings,
  full CTest 49/49 (1598.40 s); version `0.18.0`;
  `scripts/test-v0180-baseline.sh`. Join with unknown-bound borrowed operand
  rejected `text-capacity-unknown` (documented limitation). Annotated
  `v0.18.0` tag only after explicit approval (baseline result recorded in the
  final report).
- v0.19.0 bounded List of Text: done. Fixed-capacity local List of Text
  (16-byte header + inline 40-byte descriptors, `16+cap*40` bytes, cap
  `max(8,count)`/8), list{...}/empty List of Text/length/checked at
  (descriptor copy, +40 frame)/append/replace/remove/iteration/equality;
  allocation-free `runtime/bounded/bounded_list_text.{c,h}` try/strict APIs
  and `suru_bounded_text_try_validate_full` strict UTF-8/scalar validation;
  per-list conservative element-origin CFG tracking (list identity =
  list.make dest temp, `@<id>` states, joins, snapshot iteration scope,
  loop-reused local rejection, strict fixpoint split) in C `bounded.c` and
  SURU `borrowing.suru` + `escapes.suru`/`lifetimes.suru`; List of Text is
  local-only (no params/returns/globals/nesting/Map/Set/user copy-alias);
  iteration-view insertion and loop-reused local elements rejected
  `storage-escape`; extracted returns governed by 0.18 origin rules; C/SURU
  LLVM backend lowering incl. list equality; `bounded_runtime` 180 checks; 11
  new valid + 9 rejection + 2 runtime-failure fixtures plus converted
  `unsupported_text`/`text_borrow_list`; `check-bounded-memory.sh` section 16
  (C/SURU parity at `-O0`/`-O1`, legacy differential, wrappers/nm audits,
  stack boundaries 336/335 and 496/495, Text-list verifier OOM);
  0.19 docs/safety/compiler/runtime/ADR/inventory (`runtime-inventory-0.19.md`)
  /benchmark (`scripts/bench-bounded-text-0.19.sh`) and roadmap; version
  `0.19.0`; `scripts/test-v0190-baseline.sh`. Results in the final report.
- v0.20.0 bounded primitive Map/Set: done. Fixed-capacity local `Map of Int
  to Int/Bool` and `Set of Int/Bool` with dense insertion-order storage
  (Map `16+cap*16`, Set `16+cap*8`, backends `i64[2+cap*2]`/`i64[2+cap]`,
  cap `max(8,count)`/8, limit 1,048,576), literals/empties/length/contains/
  get/insert/replace/remove/add/discard/key_at/at/iteration/equality, Set
  union/intersection/difference and sorted (map.sorted_keys deferred
  `bounded-unsupported`); allocation-free `runtime/bounded/bounded_coll.{c,h}`
  try/strict APIs and new error codes 19 `duplicate map key` / 20 `map key
  missing`; single-identity CFG ownership/provenance in C `bounded.c` and
  SURU `borrowing.suru` (`@<id>` temp/slot maps, `#C<id>` keys, frozen
  snapshot map, OR-merged freeze, mismatched-id joins `unknown-storage`,
  read/equality provenance checks, strict/fixpoint split), static capacity
  inference and frame charges (`16+out_cap*8`/`16+out_cap*16`) with snapshot
  mutation rejection `storage-escape`, local-only escape rules
  (params/globals/nesting/Text `bounded-unsupported`, return/copy-alias
  `storage-escape`); C and SURU LLVM backend parity; `bounded_runtime` 255
  checks; 11 valid + 13 rejection + 3 runtime-failure fixtures;
  `check-bounded-memory.sh` section 17 (C/SURU parity `-O0`/`-O1`, legacy
  differential, wrappers/nm audits, runtime failure parity, stack boundaries
  144/143, 80/79, 464/463, 320/319, 400/399, verifier OOM); 0.20 docs/safety/
  compiler/runtime/ADR/inventory (`runtime-inventory-0.20.md`)/benchmark
  (`scripts/bench-bounded-map-set-0.20.sh`) and roadmap; version `0.20.0`;
  `scripts/test-v0200-baseline.sh`; final report
  `reports/SURU_0.20.0_Final_Development_Report.md`. Annotated `v0.20.0` tag
  created after explicit approval at commit `a9d4e6e`; tagged baseline
  49/49 green (0 warnings, 2949.73 s); v0.19.0 baseline re-run 49/49 green
  (1241.64 s).
- v0.21.0 bounded `map.sorted_keys` and collection provenance: done. Bounded
  `map.sorted_keys` for scalar Map (fresh bounded List of Int with source-Map
  capacity, C/SURU verifier and backend lowering, allocation-free try/strict
  runtime helpers, fixtures/runtime tests); explicit collection provenance
  states with up to 8 path-exclusive alternatives (absent/present/maybe/
  unknown, joins, all-alternative consumers, overflow degrades to unknown) in
  C `bounded.c` and SURU `borrowing.suru`; exact per-index List of Text
  origins (cap 64, constant replace/remove/append, conservative fallback,
  preserved `list.at` checks); canonical structured diagnostics detail
  (`class`/`function`/`line`/`op`/`variable`, `-` unavailable, control
  sanitization) with C `--diagnostics=structured`, SURU driver structured
  mode and C/SURU detail parity; default output/classes/exit codes, ABI 0.5
  and SIR 1 unchanged; docs/ADR/inventory/benchmark/fixtures/harness updates
  (`spec-0.21.md`, `features-0.21.md`, `docs/safety/*-0.21.md`,
  `docs/compiler/*-0.21.md`, `docs/runtime/*-0.21.md`,
  `scripts/bench-bounded-map-set-0.21.sh`,
  `scripts/test-v0210-baseline.sh`); version `0.21.0`.

## Conventions

- C11, `-Wall -Wextra -Wpedantic` (must stay warning-free).
- LLVM 21 pinned; LLVM usage confined to `compiler/src/backend/backend.c`.
- The IR is SURU-owned; never leak LLVM types outside the backend.
- Arithmetic semantics: add/sub/mul wrap; div/rem trap on zero divisor and
  Int64-min/-1; the optimizer must never fold trapping cases.
- When a milestone is completed, update this file, README status, CHANGELOG,
  and the feature matrix (`docs/language/features-0.2.md`).
  For 0.10.0, use `docs/language/features-0.10.md`; for 0.11.0, use
  `docs/language/features-0.11.md`; for 0.12.0, use
  `docs/language/features-0.12.md`; for 0.13.0, use
  `docs/language/features-0.13.md`; for 0.14.0, use
  `docs/language/features-0.14.md`; for 0.15.0, use
  `docs/language/features-0.15.md`; for 0.16.0, use
  `docs/language/features-0.16.md`; for 0.17.0, use
  `docs/language/features-0.17.md`; for 0.18.0, use
  `docs/language/features-0.18.md`; for 0.19.0, use
  `docs/language/features-0.19.md`; for 0.20.0, use
  `docs/language/features-0.20.md`; for 0.21.0, use
  `docs/language/features-0.21.md`.
