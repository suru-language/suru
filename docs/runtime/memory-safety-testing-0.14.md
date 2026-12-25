# Memory-Safety Testing (0.14)

Status: 0.14.0. This suite is evidence for the specified rules, not a formal
proof.

## 1. Ownership verifier fixtures

- Shared corpus: `tests/ownership/{valid,invalid}/*.sir`,
  `contracts.txt` (compiler-internal borrowed/return contract overlays),
  `ownership_expected.txt`.
- Invalid fixtures: `use_after_release`, `double_release`,
  `missing_cleanup`, `missing_transfer`, `use_after_transfer`,
  `join_mismatch`, `loop_mismatch`, `invalid_mutation_shared`,
  `incorrect_contract`, `release_of_borrowed`. Valid: owned transfer and COW
  collection mutation.
- C `tests/ownership/test_ownership.c` links C SIR reader + ownership
  verifier; SURU harness built from `units.ownership.manifest` runs the
  SURU-written ownership verifier. `scripts/check-ownership-verify.sh` (CTest
  `ownership_verify`) requires both to print identical canonical classes for
  all 12 fixtures, and C `sir-verify` to accept valid/classify non-contract
  invalid fixtures. Expected classes are checked; no `ok` on invalid fixtures.
- Existing `selfhost_verify` accepts all 54 compiler source programs plus its
  12 existing structural fixtures. C `ir_verify` (`ir_cases`,
  `optimizer_cases`, `lists_cases`, `collections*`, selfhost IR/SIR, full
  CTest) also accepts lowered/optimized modules and rejects invalid fixtures.

## 2. Runtime stress/safety tests

`tests/runtime/test_runtime_safety.c` (CTest `runtime_safety`, ASan+UBSan;
`runtime_debug`, compiled with `SURU_RUNTIME_DEBUG`) covers:

- large Text (100k bytes) length/byte length/char_code/at; large List 5000
  ints; Set 1000 inserts -> 100 unique + sorted view; Map 1000 entries;
- COW shared list detachment preserving alias value; nested list equality;
- repeated 200-iteration execution with leak balance;
- allocation failure for list/map/gather; out-of-bounds List/Set access; map
  missing key; gather on non-list;
- `SURU_RUNTIME_DEBUG` fork tests for retain/release of freed Text (diagnostic
  registry detects before dereference);
- runtime shutdown/re-init and final zero live allocations.

Existing `runtime_values` (803 checks, C-only vs mixed), `runtime_memory`,
`runtime_inventory` (84 symbols/owner rules), and `runtime_differential`
(39 checks including sanitized C layers, bootstrap direct link, deterministic
mixed-archive rebuild, C/LLVM backends) remain green.

## 3. Sanitizers, leak checks, failure injection

ASan+UBSan+LSan targets: `runtime_values`, `runtime_memory`,
`runtime_safety`, `sir_sanitized`; differential harness compiles sanitized C
layers with emitted SURU runtime object and runs leak-checked bootstrap
direct link. `SURU_RUNTIME_LEAK_CHECK=1` on program differentials. Fork-based
allocation-failure injection covers existing Text/Set plus 0.14 list/map/
gather and debug lifecycle checks; `test_runtime_safety` allocation failures
exit via runtime_error.

## 4. Differential/backend coverage

C-only vs mixed archive output/error/exit comparisons; C backend vs
SURU-written LLVM backend programs (11 + 12 fixtures) compare normalized
outputs; ownership verification runs before/after optimization and all
pipeline tests; fixed-input emitted LLVM determinism remains covered by
existing backend/selfbuild gates.

## 5. What is not covered

No mechanized proof/arbitrary-fuzzing framework; no test for direct C API
cyclic equality (unsupported, no cycle detector; adding a cycle fixture would
risk nontermination); borrowed checking is tested via side contract fixtures,
not source-level borrow inference; debug registry covers dead-object
retain/release in diagnostic builds only; C runtime/platform code is not
universally proven.
