# SURU Language Specification - Version 0.12

**Status:** Draft. Everything in `spec-0.7.md`, `spec-0.9.md`,
`modules-spec-0.8.md`, `spec-0.10.md`, and `spec-0.11.md` remains in force.

0.12 adds **no new language surface**: no new syntax, builtins, or runtime
types. It adds a SURU-written implementation of a selected subset of the
runtime library behind the unchanged public `suru_*` C ABI, a driver
`--emit=llvm-lib` mode used to compile those runtime units, and the gates
that prove equivalence and measure the fixed LLVM emission performance.

## 1. Runtime migration

Selected high-level runtime behavior is now implemented in SURU source
(`runtime/suru/text.suru`, `runtime/suru/set_algebra.suru`) and compiled by
the SURU-written LLVM backend into a runtime object. A thin C bridge
(`runtime/runtime_bridge.c`, compiled with `SURU_RUNTIME_USE_SURU`) keeps
every public `suru_*` symbol and signature in `runtime/suru_runtime.h`
unchanged, validates arguments, retains borrowed reference inputs on the SURU
path, and dispatches to the SURU implementations under internal `suru_rt_*`
symbols. Null, mismatched-kind, non-set, and non-Int/Bool/Text element-kind
cases fall back to the C reference implementation (`suru_ref_*`).

Migrated public entry points (initial D3 set):

- `suru_text_of_int`, `suru_text_of_bool`, `suru_text_join`;
- `suru_set_union`, `suru_set_intersection`, `suru_set_difference` for
  `Set of Int`, `Set of Bool`, and `Set of Text`.

All other public runtime functions remain in the C reference core. The
language-level semantics of every migrated call (values, ordering, operand
immutability, ownership, diagnostics, failure exit codes) are identical to
the C reference implementation.

## 2. Runtime archives and selection

- `build/runtime/libsuru-runtime.a` - C-only reference runtime (C core,
  platform layer, C bridge). Always available; fallback and differential
  baseline.
- `build/runtime/libsuru-runtime-mixed.a` - built by
  `scripts/build-suru-runtime.sh`: the emitted SURU runtime object plus the
  C core and platform objects and the SURU-enabled bridge. Its public
  `suru_*` defined-symbol set is verified identical to the C-only archive.

`suru build` and `suru sir-build` choose the runtime archive per invocation:
the `SURU_RUNTIME_ARCHIVE` environment variable when set, else the mixed
archive if present and readable, else the C-only archive. Self-host and
bootstrap scripts pin the C-only archive explicitly, so producing the mixed
archive has no bootstrap cycle.

## 3. Driver `--emit=llvm-lib`

`compiler/selfhost/driver/main.suru` adds `--emit=llvm-lib` for `.suru`
input. It runs the same real-module front end, semantic analysis, IR
lowering, verification, `-O0`/`-O1` optimization selection, and LLVM
backend as `--emit=llvm`, but emits only declared functions:

- no `main` definition and no `_suru_entry` function;
- no runtime entry prologue (`suru_runtime_init`, `suru_runtime_set_args`,
  `suru_runtime_shutdown`);
- top-level executable statements are rejected with
  `library_has_entry_statements` (exit 1);
- module globals are rejected with `library_has_globals` (exit 1);
- missing input (`cannot-read`, exit 1), invalid source (`invalid_source`,
  exit 1), semantic failure (`semantic_failure`, exit 1), unverifiable IR
  (`verify_failure`, exit 3), and usage errors (exit 2) follow the existing
  driver contract.

`--emit=llvm` output is unchanged.

## 4. Operation naming and `main`

`main` is an ordinary function identifier (0.2 spec). The native entry
symbol emitted for top-level statements is `main`. Both the C reference
backend and the SURU LLVM backend therefore mangle a user-declared function
named `main` to `main.1` in native object code, so a user function `main`
can never collide with the entry point, and calls to it resolve to `main.1`
in both backends. Other function names are emitted unchanged.

## 5. Verification, ownership, and tests

- `runtime_inventory` (CTest, `scripts/check-runtime-inventory.sh`): every
  public `suru_*` symbol in `runtime/suru_runtime.h` is listed once in
  `docs/runtime/runtime-inventory-0.12.md`, matches the archive export set,
  and ownership/migration markings are consistent; SURU runtime units
  contain functions only and only allowed runtime builtins.
- `runtime_values` (CTest): value, ownership, fallback, failure, and
  repeated-call cases for the migrated functions, sanitized with
  ASan+UBSan and leak detection.
- `runtime_differential` (CTest, `scripts/check-runtime-differential.sh`):
  C-only vs mixed archive over the value test, C-backend and LLVM-backend
  program paths, runtime error fixtures, sanitized C layers with the SURU
  object, direct bootstrap linking, archive ABI checks, and `--emit=llvm-lib`
  / runtime-build failure contracts (30 checks).
- `runtime_memory` (existing 556-check suite) remains green.

The bridge retains borrowed reference inputs on the SURU path so callee
auto-releases balance; fallback and error paths never retain. Details are in
`docs/runtime/memory-ownership-0.12.md`.

## 6. LLVM backend performance

The SURU-written LLVM backend no longer causes copy-on-write cloning of the
growing output list while emitting functions; the runtime's map insertion
also inserts buckets incrementally instead of rebuilding on every insert
(profiled with gprof; `perf`/debuggers are unavailable on the host).
Combined compiler source emission is byte-identical to the 0.11 emitter over
the corpus and combined source, and drops from the recorded 0.11 figure of
79,206 ms to roughly 16 s in the 0.12 benchmark (~5x), with the synthetic
scaling gate passing; see `reports/bench-llvm-backend-0.12.md` and
`docs/compiler/llvm-backend-performance-0.12.md`.

## 7. Dependencies and non-claims

Still not written in SURU: the C bootstrap compiler (trust anchor), the C
reference backend (`suru sir-build`), LLVM 21 tools (`opt`, `llc`), the host C
compiler/linker, and the C runtime core/platform (including all
non-migrated public functions). 0.12 is a partial, SURU-written runtime
behind the unchanged C ABI; it is not a C-free compiler or runtime and makes
no full-self-hosting claim.

## 8. Commands

```bash
./scripts/build-suru-runtime.sh      # builds the mixed archive
./scripts/check-runtime-inventory.sh # inventory + unit policy gate
./scripts/check-runtime-differential.sh
./scripts/bench-llvm-backend.sh      # writes reports/bench-llvm-backend-0.12.md
```
