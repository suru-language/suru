# Storage Classes (0.15)

Status: 0.15.0. All four accepted sources are documented; only bounded stack
and fixed-capacity collection (List of Int), plus C caller-region prototype,
are implemented for execution in 0.15.

## Static storage

For constants, static Text and bounded fixed data with whole-program lifetime.
Requirements: known/bounded size, validated initialization, no references to
shorter-lived storage, defined init/destruction order. 0.15: documented;
source-level static bounded values/Text pool remain legacy heap-backed on the
legacy path or rejected in bounded mode (deferred).

## Bounded stack storage

Per-function frame storage: scalar locals/temporaries and the bounded List of
Int buffer (`i64[cap+2]` = length, capacity, elements) allocated in the LLVM
entry block. Compiler accounts frame bytes (C `SURU_BOUNDED_STACK_LIMIT_BYTES`
default 1 MiB; SURU verifier fixes 1 MiB limit for prototype), rejects
oversized frames `stack-limit-exceeded`, and escape analysis rejects returning/
storing/aliasing local list storage. Early returns/scopes: stack storage is
automatically reclaimed with the frame; bounded list `collection.release` is a
verified no-op on stack memory. Recursive stack exhaustion remains an OS/
platform resource boundary documented rather than fully compiler-proven.

## Fixed-capacity storage

`runtime/bounded/bounded_runtime.c` List of Int layout:
`i64 hdr[0]=len, hdr[1]=cap, hdr[2..]=data` over compiler stack buffer or
caller buffer. Prototype capacity policy `max(8, literal count)`/empty=8; no
automatic growth or allocator. Validation checks `0<=len<=cap<=1048576`,
bounds, capacity before write; failed mutation returns error without changing
length/data (try API tests); strict wrappers report canonical errors and exit.
Caller region storage is also fixed-capacity (`base/capacity/used/align/alive`).

## Caller-supplied region

C prototype `SuruBoundedRegion` (`runtime/bounded/bounded_runtime.h`):
init with caller base/capacity/alignment, checked aligned allocation,
exhaustion, reset, destroy, reuse, invalid-access/lifetime errors. No heap
allocation. Alignment must be power of two and base aligned; arithmetic
overflow checks. Source-language region API and compiler region source use are
deferred.

## Legacy compatibility storage

Unrestricted heap-backed RC/COW objects in `runtime/suru_runtime.c` remain for
legacy/default builds; clearly labelled and not used as hidden fallback by the
strict bounded path.
