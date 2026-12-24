# Runtime Failure Injection (0.13)

Status: complete (0.13).

## 1. Mechanism

`runtime/runtime_platform.c` provides:

- `suru_test_alloc_fail_after(n)`: after `n` successful allocations,
  `checked_alloc` terminates with `runtime_error(NULL, 0, "simulated allocation
  failure")`;
- `suru_test_alloc_fail_after(-1)`: reset (disabled);
- `suru_runtime_live_allocations()`: live allocation count for leak checks;
- `suru_runtime_shutdown()` with `SURU_RUNTIME_LEAK_CHECK=1` exits non-zero if
  live allocations remain.

Fork-based child cases in `tests/runtime/test_runtime_values.c` require a
non-zero exit and the differential harness compares stderr byte-for-byte, so
failure diagnostics must match between C-only and mixed archives.

## 2. Failure points tested for 0.13 paths

| Path | Fail-after 0 | Fail-after 1 | Result |
|---|---|---|---|
| `suru_text_at` valid index | first Text object allocation fails | — | child exits non-zero with identical `"simulated allocation failure"`; C and mixed match |
| `suru_set_sorted` Int (2 elements) | output List object allocation fails | list item array allocation fails | child exits non-zero, identical diagnostic |
| `suru_set_sorted` Bool (2 elements) | output List object allocation fails | list item array allocation fails | child exits non-zero, identical diagnostic |

Existing 0.12 allocation-failure children remain: `text_of_int`,
`text_join`, `set_union` at fail-after 0.

Note: 0.13 inlines Text object+bytes allocation into one allocation, so
`text_at` has one shared allocation point for index 0; for index > 0 the SURU
path transiently allocates each traversed code-point Text and therefore can
fail later than the C reference under artificial multi-allocation failure
points. The test suite injects only the shared first-allocation point for
`text_at`; this difference is documented rather than treated as value
semantics.

## 3. Error paths exercised without allocation failure

`expect_child_fails` children and value/program tests cover exact C-reference
diagnostics for 0.13 fallback rules:

- `suru_text_at`: null (`"at on a null text"`), negative (`"text index -1 is
  negative"`), out-of-range (`"text index 3 out of range for text of length
  3"`), empty out-of-range length 0, invalid UTF-8 before target, overlong
  UTF-8; target before invalid trailing bytes is a success case;
- `suru_set_sorted`: null/non-set (`"sorted on a non-set"`), multi-element
  nested element kind (`"sorted view requires Int, Bool, or Text"`), while
  singleton/empty nested sets follow C's success behavior;
- program fixtures compare normalized stderr/exit for negative/out-of-range
  `at` on both C and LLVM backends and both archives.

## 4. Ownership on failure

Simulated allocation failure terminates the process via `runtime_error`; the
test child does not continue with partial state. Normal returns, fallbacks,
and all successful new paths are leak-checked to zero live allocations. No
test disables or weakens existing failure contracts.
