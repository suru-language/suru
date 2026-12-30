# Map/Set Allocation Audit - Version 0.20

Status: implemented slice. Evidence that supported bounded primitive
Map/Set paths are allocation-free and free of legacy runtime calls.

## Audits performed

1. `scripts/check-bounded-memory.sh` section 17 runs all valid Map/Set
   fixtures (`map_literal`, `map_mutate`, `map_eq`, `map_bool`, `set_literal`,
   `set_mutate`, `set_algebra`, `set_sorted`, `set_eq`, `set_bool`,
   `set_iter_mutate_after`) through C and SURU at `-O0`/`-O1` with
   `SURU_BOUNDED_WRAP_ALLOC=1` and `--wrap=malloc,--wrap=calloc,
   --wrap=realloc,--wrap=free` linking only `libsuru-bounded-runtime.a`;
   construction, lookups, mutations, algebra, sorted, equality, iteration and
   post-loop mutation execute with no guarded allocation.
2. `nm` on the strict binaries (C and SURU) shows no legacy
   `suru_runtime_*`, `suru_text_*`, `suru_list_*`, `suru_map_*`, `suru_set_*`,
   `suru_retain`, `suru_release` symbols.
3. `nm -u build/runtime/libsuru-bounded-runtime.a` has no `malloc`, `calloc`,
   `realloc`, `free` references; `bounded_coll.c` contains no heap API calls
   (only scalar loads/stores).
4. Runtime unit tests (`tests/bounded/test_bounded_runtime.c`) run under
   ASan/UBSan/LSan and cover success and failure paths (invalid headers,
   capacity exhaustion, duplicate/missing keys, non-canonical bools, algebra
   output capacity, sorted, equality, failure preservation) in 255 checks.
5. Runtime failure programs (`map_dup_key`, `map_get_missing`,
   `map_replace_missing`) link with wrappers and run with empty stdout and
   deterministic messages on both pipelines; verifier OOM injection on
   `map_literal` fails closed `verification-oom` (C and SURU).
6. Stack boundaries (`map_literal` 144/143, `set_literal` 80/79,
   `set_algebra` 464/463, `set_sorted` 320/319, `set_eq` 400/399) agree
   between C and SURU pipelines.

## Not covered / classified separately

Host/compiler allocations (C compiler, SURU driver, LLVM), process startup and
dynamic-loader/libc/OS allocations are outside the bounded allocation-free
guarantee. Failure paths that terminate via `suru_bounded_fail` are covered
by unit/wrapper runs; no claim is made for unsupported constructs (rejected
before code generation). The wrappers cover wrapped libc calls during the
bounded runtime execution interval.

## Evidence commands

```
nm -u build/runtime/libsuru-bounded-runtime.a
nm build/tests/... (strict bounded fixture binaries)
ctest --test-dir build -R 'bounded' --output-on-failure
scripts/check-bounded-memory.sh
```
