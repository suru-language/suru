# Text List Allocation Audit - Version 0.19

Status: implemented slice. Evidence that supported bounded List of Text paths
are allocation-free and free of legacy runtime calls.

## Audits performed

1. `scripts/check-bounded-memory.sh` section 16 runs all valid List of Text
   fixtures (plus converted `unsupported_text`, `text_borrow_list`) through
   C and SURU at `-O0`/`-O1` with `SURU_BOUNDED_WRAP_ALLOC=1` and
   `--wrap=malloc,--wrap=calloc,--wrap=realloc,--wrap=free` linking only
   `libsuru-bounded-runtime.a`; construction, indexing, append, replace,
   remove, equality, iteration and extracted-Text calls execute with no
   guarded allocation.
2. `nm` on the strict binaries (C and SURU) shows no legacy
   `suru_runtime_*`, `suru_text_*`, `suru_list_*`, `suru_retain`,
   `suru_release` symbols.
3. `nm -u build/runtime/libsuru-bounded-runtime.a` has no `malloc`, `calloc`,
   `realloc`, `free` references; `bounded_list_text.c` contains no heap API
   calls (only `memcpy`/`memset`).
4. Runtime unit tests (`tests/bounded/test_bounded_runtime.c`) run under
   ASan/UBSan/LSan and cover success and failure paths (invalid descriptors,
   bounds, capacity, headers, equality, removal clearing).
5. Runtime failure programs (`text_list_index_bad`, `text_list_capacity_bad`)
   link with wrappers and run with empty stdout and deterministic messages;
   verifier OOM injection on `text_list_literal` fails closed
   `verification-oom` (C and SURU).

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
