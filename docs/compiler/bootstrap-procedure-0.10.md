# Bootstrap procedure (0.10)

Reproduce a bootstrap from a clean checkout.

## Prerequisites

- `build/compiler/suru` built from the tree (`cmake -G Ninja -S . -B build &&
  cmake --build build`).
- LLVM 21 available to the C backend.
- A C compiler and the runtime sources (linked by `suru sir-build`).

## One-shot

    SURU_BIN=./build/compiler/suru ./scripts/bootstrap-0.10.sh

Artifacts land in `build/bootstrap/` (gitignored):

| File | Meaning |
|---|---|
| `combined.suru` | canonical compiler source (manifest union) |
| `b0`, `b1`, `b2` | the three generations |
| `combined.b0.sir`, `.b1.sir`, `.b2.sir` | SIR each generation emits for the same source |
| `record.json` | revisions, digests, environment |

The script stops at the first failed gate and leaves per-step logs in
`build/bootstrap/<step>.log`; a later run overwrites them. Generation binaries
and SIR are built as `*.candidate` files and only promoted to the canonical
names after every gate passes, so a failed run never overwrites previously
validated artifacts.

## Gates (in order)

1. `b0-build`: `suru build combined.suru -o b0`.
2. `b0-emit`: `b0 combined.suru --emit=sir -O0` -> `combined.b0.sir`.
3. `sir-verify-b0`: `suru sir-verify combined.b0.sir` prints `OK`.
4. `b1-build`: `suru sir-build combined.b0.sir -o b1 -O0`.
5. `b1-emit` + `sir-verify-b1`: B1 emits SIR; verified.
6. Gate: `cmp combined.b0.sir combined.b1.sir`.
7. `b2-build`: `suru sir-build combined.b1.sir -o b2 -O0`.
8. `b2-emit` + `sir-verify-b2`: B2 emits SIR; verified.
9. Gate: `cmp combined.b1.sir combined.b2.sir`.
10. `-O1` evidence: B0 emits optimized IR and it must equal
    `suru ir combined.suru --optimized` byte-for-byte (the optimizer runs on
    the full source with C-reference parity).
11. Corpus differential: B1/B2 `--emit=ir` == `suru ir`.
12. Promote candidates and write `record.json`.

## Check harness

    ./scripts/check-bootstrap-0.10.sh          # two runs (reproducibility)
    RUN_TWICE=0 ./scripts/check-bootstrap-0.10.sh   # one run (smoke)

Under CTest: `bootstrap_0_10` (timeout 2400s). The harness additionally
requires B1==B2 executables, record.json fields, and (when
`C_SIR_SANITIZED` is set) the sanitized C SIR adapter over the full B1 SIR.

## Expected timings (this machine)

~80-95s for the B0 SIR emit (the slowest step), ~1s each for the C builds;
the full two-run harness is ~13 minutes.
