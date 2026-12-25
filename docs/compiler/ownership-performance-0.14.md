# SURU 0.14.0 Ownership Verifier and Performance Notes

Status: 0.14.0. Authoritative measurements: `reports/bench-ownership-0.14.md`
and `reports/SURU_0.14.0_Final_Development_Report.md` §16.

## Summary

- 0.13 baseline preserved: combined SIR->LLVM emission 15,120 ms, peak RSS
  57,500 KB, total build 16,603 ms, scaling PASS
  (`reports/bench-llvm-backend-0.13.md`).
- 0.14 C pipeline (`suru ir` combined 13,254-line source): ~1.2 s wall /
  ~70 MB peak RSS including ownership verification (optimized from ~39 s
  prototype via dense slot/temp state arrays, precomputed origins, slot hash,
  global flags, live-temp pruning).
- 0.14 SURU pipeline (`driver --emit=ir-verified`): ~46 s wall / ~168 MB peak
  RSS (host-dependent). This is a known performance limitation; no ownership
  check was removed or weakened to improve timing.
- Ownership fixtures/harness and runtime/debug tests add sub-second to a few
  seconds per CTest target; full CTest results are in the final report §17.

## Measurement commands

```
cmake --build build --clean-first
/usr/bin/time -v ./build/compiler/suru ir /tmp/combined.suru > /dev/null
/usr/bin/time -v <selfhost-driver> /tmp/combined.suru --emit=ir-verified > /dev/null
./scripts/check-ownership-verify.sh
ctest --test-dir build --output-on-failure
```

`perf` is unavailable on the host; use wall time and RSS (`/usr/bin/time -v`)
and gprof when needed. No optional optimization is used to bypass required
ownership checks.
