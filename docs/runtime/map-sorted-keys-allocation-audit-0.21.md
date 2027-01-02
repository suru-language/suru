# `map.sorted_keys` and Provenance Allocation Audit - Version 0.21

Status: implemented slice. Evidence that supported 0.21 bounded paths are
allocation-free and free of legacy runtime calls.

## Audits performed

1. `scripts/check-bounded-memory.sh` section 17/0.21 fixtures run
   `map_sorted_keys`, `branch_map_join`, `text_list_exact_replace`,
   `text_list_exact_remove` through C and SURU at `-O0`/`-O1` with
   `SURU_BOUNDED_WRAP_ALLOC=1` and
   `--wrap=malloc,--wrap=calloc,--wrap=realloc,--wrap=free`, linking only
   `libsuru-bounded-runtime.a`; construction, sorted keys, provenance joins,
   exact-origin mutations and equality execute with no guarded allocation.
2. `nm` on strict binaries shows no legacy `suru_runtime_*`, `suru_text_*`,
   `suru_list_*`, `suru_map_*`, `suru_set_*`, `suru_retain`, `suru_release`
   symbols; sorted-keys strict binaries reference only bounded runtime
   symbols.
3. `nm -u build/runtime/libsuru-bounded-runtime.a` has no `malloc`, `calloc`,
   `realloc`, `free` references; `bounded_coll.c` contains no heap API calls.
4. Runtime unit tests (`tests/bounded/test_bounded_runtime.c`) run under
   ASan/UBSan/LSan and cover `suru_bounded_map_try_sorted_keys` success,
   ordering, Bool values, Typed empties, invalid capacity, capacity
   exhaustion, invalid Bool flags and source/output preservation on failure;
   harness uses the sorted-keys fixture and rejection parity.
5. Rejection parity/diagnostics: `map_sorted_keys_unknown`, `_param`,
   `_text_value`, `map_alt_overflow`, `text_list_dynamic_origin` reject with
   matching C/SURU classes and identical canonical detail lines; verifier OOM
   remains fail-closed.
6. Exact List of Text origin checks (`text_list_exact_replace`,
   `text_list_exact_remove`, `text_list_dynamic_origin`) and branch/loop
   alternative joins (`branch_map_join`, `map_alt_overflow`) agree C/SURU.

## Not covered / classified separately

Host/compiler allocations (C compiler, SURU driver, LLVM), process startup
and dynamic-loader/libc/OS allocations are outside the bounded allocation-free
guarantee. Failure paths terminating via `suru_bounded_fail` are covered by
unit/wrapper runs; unsupported constructs reject before code generation.

## Evidence commands

```
nm -u build/runtime/libsuru-bounded-runtime.a
nm <strict bounded fixture binaries>
ctest --test-dir build -R 'bounded' --output-on-failure
scripts/check-bounded-memory.sh
scripts/check-runtime-inventory.sh
```
