# Bounded Runtime (0.15)

Status: 0.15.0 prototype implementation, malloc-free, separate archive.

## Archive and components

`build/runtime/libsuru-bounded-runtime.a` built from:
- `runtime/bounded/bounded_runtime.{c,h}`: checked add/mul/align helpers,
  caller region prototype, fixed-capacity List of Int over supplied storage
  (`try_*` status APIs preserving data on failure; strict wrappers for
  generated code), no malloc/calloc/realloc/free.
- `runtime/platform/process_boundary.c`: allocation-free error formatting and
  Int/Bool output using raw POSIX `write`/`_exit`; bounded runtime
  init/shutdown; allocation guard begin/end/count + note.
- `runtime/platform/allocation_boundary.c`: boundary placeholder/no heap.
- `runtime/platform/alloc_wrap.c`: `__wrap_{malloc,calloc,realloc,free}` for
  link-time `-Wl,--wrap=...` allocation tests; archive member pulled only when
  wrapping is active.

## List of Int layout/contracts

Header `i64[2] = {len, cap}`, data `i64[cap]` following. Validation checks
non-null, cap in [0,1048576], 0<=len<=cap; bounds/capacity before write;
init checks count<=cap; append/replace/remove preserve data/length on try
failure; strict wrappers call `suru_bounded_fail` canonical message + exit 1.
Generated bounded code allocates fixed stack buffer and initializes header/
elements; no general-purpose allocation. Caller region prototype has checked
alignment/exhaustion/lifetime/reset/destroy/reuse.

## Integration

Bounded backend lowering in C and SURU-written LLVM backend uses these
functions; bounded executable links only this archive (no legacy
`suru_runtime.o`/bridge/retain/release/list heap symbols), entry uses
bounded_runtime_init/shutdown. `--bounded` C `build`/`run` and selfhost driver
`--emit=llvm --bounded`; `.sir` bounded input rejected; unsupported constructs
rejected at verification.

## Tests

`bounded_runtime` (ASan/UBSan unit tests for arithmetic/regions/lists),
`bounded_programs` (C and SURU backend slices, capacity exhaustion, bounds,
escape/unsupported rejection, allocation wrapper run + nm legacy-symbol audit,
C OOM fail-after loop, SURU controlled OOM). Bounded archive `nm -u` audit
passes with no `malloc/calloc/realloc/free` references.

## Limitations

Only List of Int + region prototype; Text/Map/Set/nested source ops/static
bounded global values unsupported/deferred. SURU-level bounded runtime units
were not implemented because safe SURU has no raw buffer syntax; raw storage
is a C platform boundary while compiler analysis/backend are SURU/C compiler
code. Diagnostics use static messages; no formatted values.
