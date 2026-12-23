# SURU Feature Matrix - Version 0.12

Everything in `features-0.11.md` is retained. 0.12 adds no language surface;
it migrates selected runtime behavior to SURU behind the unchanged ABI, adds
`--emit=llvm-lib`, and fixes LLVM emission performance.

## Runtime (SURU-written subset behind unchanged C ABI)

| Feature | Status | Notes |
|---|---|---|
| Public runtime ABI unchanged | Done | `runtime/suru_runtime.h` interface 0.5; 90 exported `suru_*` text symbols incl. internals; 84 public declarations in inventory; C-only and mixed archives have identical public symbol sets |
| C reference runtime archive | Done | `build/runtime/libsuru-runtime.a` (C core + platform + C-only bridge); always available |
| Mixed runtime archive | Done | `scripts/build-suru-runtime.sh` -> `build/runtime/libsuru-runtime-mixed.a` (SURU object + C core/platform + SURU-enabled bridge) |
| Runtime archive selection | Done | `SURU_RUNTIME_ARCHIVE` env override; else mixed if readable; else C-only; selfhost/bootstrap scripts pin C-only |
| Text constructors migrated to SURU | Done | `suru_text_of_int` (0/negatives/`INT64_MIN`), `suru_text_of_bool`, `suru_text_join`; null join falls back to C |
| Set algebra migrated to SURU | Done | `union`/`intersection`/`difference` for `Set of Int`, `Set of Bool`, `Set of Text`; ordering and operand immutability preserved |
| Fallback paths | Done | null, non-set, mismatched kind, nested/generic element kinds use `suru_ref_*` with exact C diagnostics |
| Bridge ownership | Done | Borrowed reference inputs retained on SURU path only; callee auto-release balances; fallback paths never retain; no wrapper->SURU->wrapper recursion |
| Runtime unit policy | Done | Functions only, no top-level statements/globals/I/O/recursion/calls to migrated public symbols; checked by inventory script |
| Runtime unit build gates | Done | `--emit=llvm-lib` pipeline; no `main`/`_suru_entry`; `opt -passes=verify`; `llc`; expected 15 `suru_rt_*` symbols; allowlisted undefined primitives; ABI equality gate; atomic archive promotion |
| Driver `--emit=llvm-lib` | Done | Declared functions only; rejects entry statements (`library_has_entry_statements`) and globals (`library_has_globals`); exit codes match driver contract |
| User function named `main` | Done | Mangled to `main.1` in both C and LLVM backends so it never collides with native entry `main` |

## Runtime tests

| Test | Status | Notes |
|---|---|---|
| Runtime inventory CTest | Done | `runtime_inventory` (6 checks) |
| Runtime values CTest (sanitized) | Done | `runtime_values` (59 checks; ASan+UBSan+leak) |
| Runtime differential CTest | Done | `runtime_differential` (28 checks): C-only vs mixed value test, 6 C-backend + 7 LLVM-backend program differentials, runtime-error fixtures, sanitizer variant, bootstrap direct link, llvm-lib/runtime-build failure contracts |
| Existing runtime memory CTest | Done | `runtime_memory` (556 checks) still green on layered sources |
| Runtime/ownership/ABI/platform/bootstrap/migration/testing docs | Done | `docs/runtime/*-0.12.md` |

## LLVM backend performance

| Item | Status | Notes |
|---|---|---|
| Emitter output-list COW aliasing removed | Done | Buffered function emission no longer re-appends through aliases; byte-identical `.ll` |
| Runtime map insertion hot path | Done | Incremental bucket insertion (`map_buckets_ensure`/`map_insert_v`) replaces per-insert rebuild |
| Performance improvement | Done | Combined SIR->LLVM emission ~79.2 s (0.11 record) -> ~16 s (0.12 benchmark), ~5x; `.ll` byte-identical; scaling gate PASS |
| Benchmark | Done | `scripts/bench-llvm-backend.sh` -> `reports/bench-llvm-backend-0.12.md` |

## Still C/LLVM-backed (unchanged from 0.11)

| Component | Status |
|---|---|
| C bootstrap compiler (`suru`) | Trust anchor; builds the driver |
| C reference backend (`backend.c` + `suru sir-build`) | Reference implementation and fallback |
| LLVM 21.1.8 tools (`opt`, `llc`) | Verification and object emission |
| Host C compiler/linker | Link + program runtime |
| C runtime core/platform and all non-migrated public functions | Reference implementation, fallback, and platform boundary |
| Full self-hosting (C-free compiler/runtime) | Not claimed; C dependencies remain |
