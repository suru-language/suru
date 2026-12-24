# Runtime Testing (0.13)

Status: complete (0.13). This document records the 0.13 runtime test strategy
and coverage.

## 1. Value differential: `tests/runtime/test_runtime_values.c`

The same C test is compiled against the C-only and mixed archives by
`scripts/check-runtime-differential.sh`; stdout, stderr, and exit status must
match byte-for-byte. 0.13 grows the suite to 803 checks (from 59 in 0.12),
covering:

- existing 0.12 cases: Text constructors, join, set algebra, ownership,
  nested set fallback, allocation failures, repeated calls;
- `suru_text_at`: ASCII, 2/3/4-byte UTF-8, combining marks, astral emoji,
  shared operand, target before invalid trailing UTF-8, error cases (null,
  negative, empty, out-of-range, malformed UTF-8, overlong UTF-8), and
  allocation failure at allocation point 0;
- `suru_set_sorted`: Int ascending, duplicates, empty/singleton, extremes
  (INT64_MIN/INT64_MAX), source unchanged, Int output element kind, shared
  source; Bool false-before-true, empty/singleton, output element kind;
  fallback for Text sets (byte order), singleton/empty non-orderable sets,
  and multi-element nested-set error (`"sorted view requires Int, Bool, or
  Text"`); allocation failure at points 0 and 1;
- structural equality: Int, Bool normalization, Text valid/invalid bytes,
  identity/both-null/one-null, ignored `kind`, List order, Set unordered
  membership, Map unordered associations and mismatches, nested set-of-list,
  map-of-set, list-of-map, shared/aliased children;
- deterministic randomized differential (`test_randomized_differential`, fixed
  seed): 40 iterations of Int/Bool sorted sets plus 40 randomized `text_at`
  code-point accesses, verified against independent ascending/membership/
  expected-codepoint checks and differentially against C-only;
- failure injection fork cases via `suru_test_alloc_fail_after(n)` and exact
  diagnostic stream equality;
- repeated migrated calls and `expect_live(0)` before shutdown.

## 2. Program differential

`scripts/check-runtime-differential.sh` (39 checks) compiles 11 C-backend
programs and 12 LLVM-backend programs (SIR -> `--emit=llvm` -> opt verify ->
llc -> cc) against both archives and compares normalized output/exit with the
reference build: existing text/set/nested/user-main/error fixtures plus
`text_at_values`, `sorted_values` (including Map sorted keys for Text, Int,
and Bool keys), `err_text_at_negative`, and `err_text_at_range`. The LLVM
list also runs `examples/text.suru` and `examples/set_algebra.suru`. The
harness also builds the mixed archive twice from the same inputs and requires
byte-identical emitted LLVM IR and archive (deterministic rebuild gate).

## 3. Sanitizers and bootstrap

- Sanitized C layers (`-fsanitize=address,undefined`, ASan+UBSan+LSan) link
  with the emitted SURU runtime object and run the full value test; output
  must match the reference.
- Bootstrap direct-link test emits runtime LLVM with a C-only-built driver,
  compiles it, links with sanitized C layers + bridge + SURU object, and runs
  a new-API program leak-checked and sanitizer-clean.
- `scripts/build-suru-runtime.sh` gates: no main/entry, opt verify, expected
  18 `suru_rt_*` symbols, allowlisted undefined symbols only, public ABI
  equality, deterministic archive promotion; the driver runs from the scratch
  directory with input `runtime.suru` so the emitted LLVM diagnostic filename
  is path-independent and rebuilds are byte-identical.
- `scripts/check-runtime-inventory.sh`: 84 header symbols vs inventory doc vs
  C-only archive, owner/migration consistency, expected migrated set,
  functions-only units, allowed builtins, no calls to migrated public names.

## 4. Full regression

`ctest --output-on-failure` runs the 0.13 CTest suite (44 tests, including
`runtime_values`, `runtime_memory`, `runtime_inventory`, `runtime_differential`,
selfhost/LLVM harnesses). Baseline scripts `scripts/test-v0100-baseline.sh`
through `scripts/test-v0120-baseline.sh` reproduce released versions, and
`scripts/test-v0130-baseline.sh` reproduces 0.13.0 from the annotated tag
(re-run green: 44/44, 356.01 s).

## 5. Limitations

`perf` is unavailable on the development host; performance uses timed
benchmarks and gprof. Fuzzing is deterministic randomized differential inside
the value test (fixed seed), not exhaustive arbitrary byte fuzzing. Cycles are
not constructible from compiled SURU values, so they are not testable through
the language; direct C API construction of cyclic object graphs is outside
the supported value model because equality has no cycle detector (documented
in `runtime-migration-0.13.md` §3).
