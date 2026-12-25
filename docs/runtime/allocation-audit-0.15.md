# Allocation Audit (0.15)

Status: 0.15.0. Distinguishes compiler-host allocations from generated
program allocations and audits the strict bounded path.

## Strict bounded program path

- Generated bounded code uses stack `alloca` only for List of Int buffer
  (`i64[cap+2]`) and scalar values; no heap object construction or retain/
  release/detach calls.
- Bounded runtime (`bounded_runtime.c`, `process_boundary.c`) uses raw POSIX
  `write`/`_exit`/`errno`, no malloc/calloc/realloc/free; archive symbol audit
  `nm -u build/runtime/libsuru-bounded-runtime.a` finds no references to
  `malloc/calloc/realloc/free`.
- Bounded executable links only `libsuru-bounded-runtime.a`; nm audit verifies
  no legacy `suru_runtime_init/shutdown`, `suru_list_int`,
  `suru_list_append_int`, `suru_retain`, `suru_release` symbols.
- Link-time wrappers (`-Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc,
  --wrap=free -Wl,-u,__wrap_*`) installed for strict tests; bounded runtime
  init begins guard, shutdown ends; any wrapped allocation during active
  execution writes `bounded runtime: prohibited heap allocation` and exits 99.
  `bounded_programs` runs slice/capacity/bounds with wrappers and requires
  expected outputs/exits (no exit 99).
- Platform/libc startup/dynamic-loader allocations outside guarded execution
  are not claimed eliminated; only strict safe program operations are
  allocation-free as above. `show` uses raw write (no stdio printf heap
  reliance).

## Compiler-host allocations

C compiler/verifier and selfhost driver allocate on the host heap; these are
compiler-host allocations, audited separately and not attributed to safe
program execution. C verifier allocations are fail-closed with deterministic
injection (`SURU_VERIFY_FAIL_ALLOC_AFTER`, `verification-oom`); SURU verifier
uses host runtime with controlled nonzero failure injection
(`SURU_TEST_ALLOC_FAIL_AFTER`) and no acceptance.

## Legacy path

Default/legacy programs use `runtime/suru_runtime.c` heap allocator
(checked_alloc/malloc) for objects; these are explicitly legacy and not
labelled allocation-free. Bounded mode rejects unsupported legacy features
before emission rather than falling back.
