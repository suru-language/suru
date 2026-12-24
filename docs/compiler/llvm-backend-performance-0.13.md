# LLVM Backend Performance (0.13)

Status: complete (0.13). This document records profiling, the 0.13 runtime
allocation optimization, the equivalence checks, and measured results.

## 1. Starting point

The 0.12 benchmark (`reports/bench-llvm-backend-0.12.md`) recorded the
canonical combined compiler input (12,111 lines -> 40,298 SIR lines -> 84,587
LLVM IR lines): SIR -> LLVM emission 15,948 ms; total native build 17,461 ms;
C reference `suru sir-build -O0` 1,454 ms. `perf` is unusable on the
development host (no usable PMU permissions), so profiling used a
gprof-instrumented native driver: `clang-21 -O1 -pg -c combined.ll` plus
`cc -O1 -pg` for `runtime/suru_runtime.c`, `runtime/runtime_platform.c`, and
`runtime/runtime_bridge.c` (C-only), linked into a driver that was run on the
combined SIR.

## 2. Profile findings

The flat gprof profile (instrumented run ~59 s; relative shares distorted by
`-pg` call overhead but hotspot ordering informative) showed:

- `suru_text_from_cstr` 24,318,013 calls, `text_new` 43,890,558 calls,
  `checked_alloc` 100,678,322 calls; ~43M `suru_list_at_text` and ~46M
  `object_new` calls. Each Text object allocated a `SuruObject` and a
  separate byte buffer (two `checked_alloc` calls), then freed both on
  release.
- `suru_retain` and `suru_release` were each called billions of times
  (SSA/value ownership traffic from the emitted self-hosted driver); they are
  inherent to the current ABI-driven emitter and were not changed.
- `map_find_v`/`map_rebuild`, list access checks, and equality calls were the
  next tier. `map_rebuild` remains on remove/COW paths from 0.12; no safe
  incremental-removal change was attempted in 0.13.

## 3. Change

`runtime/suru_runtime.c` now allocates Text objects with inline bytes via
`text_alloc_raw`: one `checked_alloc` for `sizeof(SuruObject) + len + 1`,
with `u.text.bytes` pointing immediately after the object header. `text_new`
and `suru_text_gather` use it, and `suru_release` frees the single block for
`OBJ_TEXT`. Overflow is checked before addition; `len`/`bytes`/`cp_len`/
`hash` behavior is unchanged. Public ABI, bridge layout access, ownership,
UTF-8 handling, equality, hashing, and emitted LLVM IR are unchanged.

This targets the largest profile-backed runtime cost (allocation/free count
for Text construction) and also reduces peak RSS.

## 4. Equivalence gate

- Emitted LLVM for a fixed input SIR (`combined.sir` produced from the 0.13
  source tree) was diffed between the pre-change C-only runtime driver and
  the post-change driver: `cmp` reports byte-identical output.
- Existing LLVM backend differential/self-build/selfhost determinism gates
  remain unchanged and run in CTest.
- Runtime semantics are covered by `runtime_memory`, expanded
  `runtime_values` (803 checks, C-only vs mixed byte-identical), and
  `runtime_differential` (39 checks spanning values, 11 C-backend programs,
  12 LLVM-backend programs, sanitized layers, bootstrap direct link,
  deterministic mixed-archive rebuild, and failure contracts).
- No emitter source or emitted-instruction format change was made in 0.13.

## 5. Results

`scripts/bench-llvm-backend.sh` -> `reports/bench-llvm-backend-0.13.md`.
Same-host pre-change run used the HEAD C-only runtime archive
(`/tmp/kilo/oldrt/libsuru-runtime.a`); post-change used
`build/runtime/libsuru-runtime.a`.

| Metric (combined input) | 0.12 record | 0.13 pre-change | 0.13 measured |
|---|---|---|---|
| Front end `--emit=sir` (ms) | 17,751 | 17,711 | 16,901 |
| SIR -> LLVM `--emit=llvm` (ms) | 15,948 | 15,986 | 15,120 |
| `opt -passes=verify` (ms) | 127 | 122 | 131 |
| `llc` (ms) | 1,363 | 1,524 | 1,325 |
| `cc` link (ms) | 23 | 22 | 27 |
| **Total native build (-O0)** (ms) | **17,461** | **17,654** | **16,603** |
| C reference `suru sir-build -O0` best-of-3 (ms) | 1,454 | 1,427 | 1,441 |
| Peak RSS driver `--emit=llvm` (KB) | 67,828 | 67,372 | 57,500 |

Four input categories measured before/after in 0.13 (`driver --emit=llvm`,
best of 3 where noted; pre-change used `/tmp/kilo/oldrt/libsuru-runtime.a`,
post-change used `build/runtime/libsuru-runtime.a`):

| Category | Size | Pre-change MS | Measured MS | Notes |
|---|---|---|---|---|
| Canonical combined compiler source | 12,111 lines / 40,298 SIR lines | 15,986 | 15,120 | includes read + verify + opt + emit |
| Small program (`small.suru`) | 7 lines | 6 | 4 | best of 3; front end 7 -> 6 ms |
| Collection-heavy synthetic | 480 lines | 171 | 144 | best of 3; front end 211 -> 176 ms |
| Synthetic scaling N / 2N | 100 / 200 functions | 103 / 205 | 92 / 186 | best of 3; pre limit 460 ms, post limit 422 ms; both PASS |

Inline Text allocation improves combined SIR->LLVM emission from 15,986 to
15,120 ms (~1.06x), small program 6 -> 4 ms, collection-heavy 171 -> 144 ms,
N/2N 103/205 -> 92/186 ms, and driver peak RSS from 67,372 to 57,500 KB on
this host; timings vary with host state. End-to-end native build remains
~11.5x the C reference backend and is not claimed at parity.

## 6. Remaining limits

- The emitted driver still performs very high retain/release and map lookup
  traffic driven by the self-hosted compiler's data structures; reducing that
  would require source-level representation changes or emitter/ABI changes
  with larger correctness/format impact.
- `perf` remains unavailable; profiling used gprof on an instrumented driver.
- No further optimization was attempted without both a clear profile target
  and a byte-identical-output gate.
