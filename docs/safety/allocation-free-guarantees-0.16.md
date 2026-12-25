# Allocation-Free Guarantees (0.16)

Status: 0.16.0. Scope: supported strict bounded subset only.

## Guaranteed mechanism/evidence

For strict `--bounded` programs using scalar Int/Bool, local fixed-capacity
List of Int/Bool and static Int/Bool globals:
- Generated LLVM uses stack alloca/static globals/bounded runtime helper
  calls only; no legacy managed-runtime retain/release/list/global guard calls
  and no heap allocation APIs for these operations.
- Bounded runtime archive (`bounded_runtime`, `process_boundary`,
  `allocation_boundary`, optional `alloc_wrap`) uses raw write/_exit and
  bounded checks; no malloc/calloc/realloc/free symbols (`nm -u` audit in
  `bounded_programs`).
- Strict bounded executables link only `libsuru-bounded-runtime.a`; nm audits
  verify absence of legacy `suru_runtime_*`, `suru_list_*`, `suru_retain`,
  `suru_release`, `suru_global_uninitialized` symbols.
- Allocation wrappers active during runtime init..shutdown (`--wrap=malloc/
  calloc/realloc/free` forced) abort with `prohibited heap allocation` on any
  wrapped call; success/capacity/bounds/Bool/global paths run normally under
  guard. Compiler-host and dynamic-loader/libc startup outside guard are
  classified separately and not claimed allocation-free.
- Unsupported constructs rejected before LLVM emission, no silent legacy
  fallback; error paths use deterministic bounded runtime exit and were also
  wrapper-audited.

## Not claimed

No claim for entire host process; no claim for legacy/default path (uses
RC/COW heap); no claim for bounded Text/Map/Set/nested/region source values
(unsupported/deferred); no formal proof that libc/OS/kernel internals make no
incidental allocations; compiler-host allocations intentionally separate.
No security guarantee beyond documented checks; no concurrency guarantees.
