# SURU Feature Matrix - Version 0.10

Everything in `features-0.9.md` is retained. 0.10 adds no language features;
it adds the bootstrap (reproducible self-recompilation) milestone.

## Bootstrap

| Feature | Status | Notes |
|---|---|---|
| B0 seed from C bootstrap compiler | Done | `suru build combined.suru -o b0` |
| B1 built from B0 SIR | Done | `suru sir-build` (no C front end) |
| B2 built from B1 SIR | Done | `suru sir-build` (no C front end) |
| Cross-generation SIR equality | Done | B0 == B1 == B2 byte-identical |
| B1/B2 executable fixpoint | Done | SHA-256(B1) == SHA-256(B2) |
| B1/B2 corpus differential | Done | `--emit=ir` == `suru ir` |
| Cross-run reproducibility | Done | two runs, identical digests |
| Manifest validation (missing/duplicate units) | Done | bootstrap rejects, harness checks |
| Atomic promotion of artifacts | Done | `*.candidate` promoted only after every gate |
| Invalid source handling (B1/B2) | Done | exit 1, class matches C reference |
| Invalid SIR handling | Done | `sir-verify` ERR, `sir-build` fails; 15 fixtures rejected |
| Repeated invocations | Done | 3x B1/B2 identical, leak-free |
| Failure recovery | Done | failed run preserves prior validated artifacts |
| Leak-checked B1/B2 | Done | `SURU_RUNTIME_LEAK_CHECK=1` |
| Sanitized C SIR adapter over full B1 SIR | Done | ASan+UBSan+leak |
| Bootstrap benchmark | Done | `reports/bench-bootstrap-0.10.md` |

## Still C/LLVM-backed

| Component | Status |
|---|---|
| `suru sir-build` (SIR -> object -> link) | C/LLVM backend adapter |
| Self-hosted backend | Not started (roadmap stage 9 remainder) |
