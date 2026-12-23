# SURU Runtime Differential Testing (0.12)

Status: complete (0.12). This document lists the 0.12 runtime verification
gates and what each proves.

## 1. Harnesses and CTests

| CTest / script | What it checks |
|---|---|
| `runtime_memory` (`tests/runtime/test_runtime_memory.c`) | Existing 556-check C runtime model: value kinds, collections, ownership/COW, allocator failure injection, process builtins, leak accounting. Still compiles the layered C sources and passes. |
| `runtime_values` (`tests/runtime/test_runtime_values.c`, compiled with ASan+UBSan) | Migrated Text and set algebra value/ownership cases, null/mismatched/nested fallback paths, repeated calls, live-allocation checks; runs with leak detection. |
| `runtime_inventory` (`scripts/check-runtime-inventory.sh`) | `docs/runtime/runtime-inventory-0.12.md` lists every declared `suru_*` symbol exactly once, matches the archive's exported symbol set, migrated/owner markings are consistent, and SURU runtime units contain functions only and only allowed builtins. |
| `runtime_differential` (`scripts/check-runtime-differential.sh`) | Full differential between the C-only archive and a freshly built mixed archive; see below. |

## 2. `check-runtime-differential.sh` details

The harness builds a self-hosted driver against the C-only archive, builds
the mixed archive in a private temp dir via `scripts/build-suru-runtime.sh`,
then performs 30 checks across these groups:

1. **Archive/ABI gates:** mixed archive reports SURU symbols, emitted
   `runtime.ll` defines no `main`/`_suru_entry`, passes `opt -passes=verify`,
   and its public `suru_*` symbol set equals the C-only archive; the mixed
   archive's objects reference SURU implementations (e.g.
   `suru_rt_text_of_int`).
2. **Value test differential:** compiles `tests/runtime/test_runtime_values.c`
   against both archives and compares stdout/stderr/exit with
   `SURU_RUNTIME_LEAK_CHECK=1`; the same mixed binary is run twice and output
   must repeat.
3. **Program differential (C backend):** seven synthetic programs exercising
   `text_of` edge values, Text join, Int/Bool/Text set algebra (including
   operand immutability), nested fallback sets, and runtime error paths
   (`get` missing key, invalid `at` index). Built with `suru build` against
   both archives; stdout, exit codes, and `:LINE:`-normalized stderr must
   match and programs run leak-checked.
4. **LLVM backend path:** eight programs (the value/set fixtures plus a user function named `main`, and
   `examples/text.suru`, `examples/set_algebra.suru`) are emitted from SIR
   via driver `--emit=llvm`, verified with `opt`, objectified with `llc`, and
   linked with each archive; output/exit/diagnostics are compared against the
   reference build and both archives.
5. **Sanitized C layers with SURU object:** `suru_runtime.c`,
   `runtime_platform.c`, and `runtime_bridge.c` compiled with ASan+UBSan,
   linked with the llc-compiled runtime object and the value test; run with
   leak detection and UBSan halt-on-error; stdout must match the reference.
6. **Bootstrap direct link:** the C-only-linked driver emits SIR -> LLVM for
   a small program, llc produces the object, and it is linked directly with
   the sanitized C core/platform/bridge objects plus the emitted runtime
   object, without going through the mixed archive; leak/ASan/UBSan run must
   match the reference program.
7. **Failure contracts:** `--emit=llvm-lib` rejects programs with top-level
   entry statements (`library_has_entry_statements`, exit 1) and modules
   with globals (`library_has_globals`, exit 1), accepts functions-only
   libraries with no `main`/`_suru_entry`, rejects missing input (exit 1) and
   bad usage (exit 2); `build-suru-runtime.sh` rejects a path-traversal
   manifest entry (`invalid unit path`) and a duplicate manifest entry
   (`duplicate source unit`).

All 30 checks pass on the 0.12.0 tree (see the final development report for
the recorded run).

## 3. What is not covered

- Differential testing compares observable behavior, allocations, and
  normalized diagnostics; it is not a formal proof of equivalence.
- Sanitizer/leak runs are evidence, not a formal memory-safety guarantee.
- The on-disk C-only archive path is overridable via `SURU_RUNTIME_ARCHIVE`,
  so the harness can be pointed at a different build directory when needed.
