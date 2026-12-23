# LLVM Backend Performance (0.12)

Status: complete (0.12). This document records the 0.12 performance work on
the SURU-written LLVM backend and runtime, the equivalence gate that kept it
semantics-preserving, and the measured results.

## 1. Starting point

The 0.11 benchmark (`reports/bench-llvm-backend-0.11.md`) recorded combined
compiler source (12,013 lines -> 39,999 SIR lines -> 84,042 LLVM IR lines):
SIR -> LLVM emission 79,206 ms; total native build 80,595 ms; C reference
`suru sir-build -O0` 1,330 ms (~60.6x wall-clock difference). `perf` and
debugger-based sampling are blocked on the development host (PMU
permissions, `ptrace_scope=1`), so profiling used a gprof-instrumented
native driver (`clang-21 -O1 -pg` on the emitted `.ll` plus `cc -pg` for the
runtime).

## 2. Findings and changes

- **Emitter output buffering.** `llvm_emit_function` held aliases of the
  global `llvm_lines` list while emitting blocks, then re-appended through
  them. Copy-on-write aliasing caused repeated copying of the growing output
  list. The function now swaps the outer list into a local, emits the body
  into a fresh list, restores the outer reference, clears the local, and
  then emits entry, preamble, body, and closing brace in order. The preamble
  still holds all allocas in the entry block in the correct order.
- **Runtime map insertion.** gprof showed `suru_map_insert` dominating the
  remaining time because it called `map_rebuild` on every insertion
  (hundreds of thousands of full rehashes while building string/IR maps).
  `runtime/suru_runtime.c` now has `map_buckets_ensure` (allocates/grows only
  when the load factor requires it) and `map_insert_v` inserting directly
  into a bucket slot; `map_rebuild` remains for remove/clone paths. This
  keeps exact map semantics and is verified by the existing runtime cache.

## 3. Equivalence gate

- Before/after emitted `.ll` is byte-identical for all 54 corpus programs
  and for the combined compiler source (diffed in a private worktree probe
  and enforced by the `llvm_backend`/`llvm_selfbuild` determinism checks).
- `opt -passes=verify` passes on all emitted `.ll` and the combined source.
- Runtime semantics are covered by `runtime_memory` (556 checks),
  `runtime_values` (59 checks), `runtime_differential` (28 checks), and the
  existing LLVM backend differential/self-build/reliability harnesses.

## 4. Results

`scripts/bench-llvm-backend.sh` -> `reports/bench-llvm-backend-0.12.md`
(same canonical combined input; exact timings depend on host load: 12,111
lines -> 40,298 SIR lines -> 84,587 LLVM IR lines on the 0.12 tree):

| Stage | 0.11 record (ms) | 0.12 measured (ms) |
|---|---|---|
| Front end: driver `--emit=sir` | 90,646 | 17,751 |
| SIR -> LLVM: driver `--emit=llvm` (read+verify+opt+emit) | 79,206 | 15,948 |
| `opt -passes=verify` | 127 | 127 |
| `llc` | 1,241 | 1,363 |
| `cc` link | 21 | 23 |
| **Total native build (-O0)** | **80,595** | **17,461** |
| C reference `suru sir-build -O0` (best of 3) | 1,330 | 1,454 |

SIR -> LLVM emission speedup against the recorded 0.11 figure: ~5.0x.
Total native build is ~12x the C reference (down from ~60x). Synthetic
scaling (driver `--emit=llvm`, 100 -> 200 functions): 98 -> 208 ms, gate PASS
(limit 443 ms). Peak RSS for the combined-source emission ~68 MB; `llc`
~93 MB; C reference ~99 MB.

## 5. Remaining limits

- Emission is still done by building textual LLVM IR with SURU lists and
  registers; it is ~12x slower than the C reference backend end to end and
  is not claimed to be at parity. Further optimization would require
  profiling again after this change and is not part of 0.12.
- The 0.11 baseline number is a recorded historical measurement; host state
  affects absolute timings. The byte-identical `.ll` gate and functional
  differentials, not the timing ratio alone, are the correctness contract.
