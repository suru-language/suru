# SURU 0.14.0 Development Notes (Performance and Measurements)

Status: 0.14.0; authoritative final report:
`reports/SURU_0.14.0_Final_Development_Report.md`.

## Measurements snapshot (to be updated by final benchmark run)

- 0.13 baseline: combined compiler source SIR->LLVM emission 15,120 ms,
  driver peak RSS 57,500 KB, total native build 16,603 ms
  (`reports/bench-llvm-backend-0.13.md`).
- 0.14 ownership verifier runs inside C `ir_verify` and SURU `verify_module`;
  measured overhead and corpus/fixture times are recorded in
  `reports/bench-ownership-0.14.md` and the final report §16.
- No ownership check is removed or weakened for performance. SSA temp
  back-edge skipping, state-map per-function lifetime and fixed-point bounds
  keep verification overhead proportional to function IR size.

## Measurement method

Use `scripts/bench-llvm-backend.sh` (driver build + combined SIR->LLVM, small
and collection-heavy inputs, N/2N scaling, RSS) with `REPORT_PATH` set to a
0.14 report, plus timed `suru ir combined.suru` / `driver … --emit=ir-verified`
runs for ownership verifier time and compiler RSS. `perf` remains unavailable
on the test host; timing/RSS and gprof are used. Record unoptimized vs verified
timings and any regressions honestly.
