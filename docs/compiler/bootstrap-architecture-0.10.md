# Bootstrap architecture (0.10)

How SURU recompiles itself, and which parts are SURU vs C/LLVM.

## Generation model

    C bootstrap compiler (suru build)
            │
            ▼
           B0  ── --emit=sir ──► SIR0 ── sir-verify ── sir-build ──► B1
                                                                     │
                                             B1 ── --emit=sir ──► SIR1 ── sir-verify ── sir-build ──► B2

- **B0** is built once by the C bootstrap compiler. It is the trust anchor.
- **B1** is built from B0's SIR by `suru sir-build`, which reads SIR and runs
  the C/LLVM backend. The C SURU front end is never invoked.
- **B2** is built the same way from B1's SIR.

## What runs where

| Step | Runs on | Self-hosted? |
|---|---|---|
| Lex/parse/semantic/IR/verify/optimize/SIR emit | B0, B1, B2 (SURU-written driver) | Yes |
| SIR read + verify | `suru sir-verify` / `suru sir-build` (C) | No (backend side) |
| SIR -> object -> link | `suru sir-build` (C/LLVM) | No |
| Runtime | `runtime/suru_runtime.c` | No |

The front/middle end is entirely SURU (the driver is `compiler/selfhost/
driver/main.suru`, built from the manifest union). The backend handoff and
runtime are C/LLVM.

## Source input

Each generation processes the same `combined.suru`: the deterministic
concatenation of `compiler/selfhost/units.driver.manifest`. There is no
per-generation source variation, so any SIR difference is a compiler bug, not
an input difference.

## Why the fixpoint holds

B1 and B2 are built from byte-identical SIR by the same `suru sir-build`, so
they are byte-identical executables. B0 differs because the C bootstrap
compiler (not SURU) produced it; only B1/B2 participate in the fixpoint.
