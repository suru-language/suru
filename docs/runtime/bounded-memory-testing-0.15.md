# Bounded Memory Testing (0.15)

Status: 0.15.0.

## Suites

- `tests/bounded/test_bounded_runtime.c` (CTest `bounded_runtime`,
  ASan+UBSan): checked arithmetic/alignment/overflow; caller region init/
  aligned alloc/exhaustion/reset/reuse/destroy/invalid access/lifetime/bad
  alignment; List of Int init/len/at/replace/append/remove, exact capacity/
  +1/empty/negative/oversized/corrupt headers, failed append preserves data/
  length, remove shift/append-after-remove, null list.
- `tests/bounded/programs/*.suru` + `scripts/check-bounded-memory.sh` (CTest
  `bounded_programs`):
  - C backend `--bounded`: success slice output expected, capacity
    exhaustion exit 1 with static message and intact prior output, invalid
    index exit 1, escape return rejected `storage-escape`, unsupported Text
    rejected `bounded-unsupported`, stack limit env rejection;
  - allocation wrappers linked + executed and required to keep normal
    behavior (no forbidden allocation exit); bounded archive `nm` audit no
    heap symbols; bounded executable no legacy runtime symbols;
  - SURU-written LLVM backend `--emit=llvm --bounded`: same success output and
    capacity behavior, opt verify/llc/native execution, wrapper-linked run,
    nm legacy-symbol audit; escape/unsupported exit 3 verify_failure; bounded
    SIR input rejected exit 2;
  - C verifier OOM fail-after 0..10 requires nonzero and `verification-oom`;
    SURU verifier injection requires controlled nonzero and no output.
- Existing 0.14 tests remain: ownership fixtures (12), runtime safety/debug,
  runtime values/differential (39 checks), sanitizers, LLVM/selfhost/
  bootstrap/baselines.

## Notes

Compiler host allocation auditing is separate from generated program
allocation. Allocator wrapper covers linked objects/wrapped libc references;
dynamic loader/libc startup outside guard is documented, not claimed absent.
No runtime failure test was removed; legacy path tests continue to run.
