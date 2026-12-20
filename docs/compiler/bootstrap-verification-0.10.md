# Bootstrap verification (0.10)

Evidence that the bootstrap is reproducible and the self-hosted compiler is
trustworthy, with what each check does and does not prove.

## Evidence summary

| Check | Command | Proves |
|---|---|---|
| Cross-gen SIR equality | `cmp combined.b0.sir combined.b1.sir` (and b1/b2) | SURU front/middle end is deterministic and self-consistent |
| Executable fixpoint | `cmp b1 b2` | B1 reproduces itself byte-for-byte |
| Corpus differential | `b1/b2 --emit=ir` == `suru ir` | Self-hosted driver matches the C reference on real programs |
| Cross-run | harness runs pipeline twice, compares digests | Reproducible from the same checkout |
| Manifest validation | harness feeds missing/duplicate manifests | Missing and duplicate units are rejected |
| Failure recovery | harness runs bootstrap with a failing compiler | Prior validated artifacts survive a failed run |
| Invalid source | B1/B2 on syntax/semantic-invalid fixtures | Exit 1 with `invalid_source`/`semantic_failure`, matching C exit status |
| Invalid SIR | `sir-verify`/`sir-build` on malformed SIR + 15 fixtures | Malformed SIR is rejected |
| Repeated invocations | B1/B2 3x on one input | Identical output, no leaks |
| Leak check | `SURU_RUNTIME_LEAK_CHECK=1 b2 <prog> --emit=ir` | No runtime leaks on corpus programs |
| Sanitized SIR adapter | `c_sir_sanitized --valid combined.b1.sir` | C reader/verifier/optimizer memory-clean on 31K-line SIR |
| Benchmark | `scripts/bench-bootstrap-0.10.sh` | Predictable scaling, recorded timings |

All of the above are wired into CTest `bootstrap_0_10` (except the benchmark,
which is a manual/report script).

## What this does NOT prove

- That the C/LLVM backend is correct (it remains the trust anchor; the SIR
  adapter is only checked for memory safety and type acceptance).
- That the C bootstrap compiler is correct (B0 is trusted by construction).
- Full self-hosting: the backend handoff is still C/LLVM
  (`compiler-dependencies-0.10.md`).

## Trust chain

    C bootstrap compiler (trusted) ─► B0 ─► SIR0 ─► B1 ─► SIR1 ─► B2
                                          └── SIR0 == SIR1 == SIR2 (proven)
                                              and B1 == B2 (proven)

Once B0 is trusted, the equality gates show B1 and B2 are the same
compiler, so any future change to the SURU sources can be validated by
re-running the bootstrap and checking the gates.

## Failure modes

- SIR mismatch: a non-determinism or a compiler bug between generations; the
  script prints the first differing lines (`diff | head`).
- Fixpoint mismatch: `sir-build` produced different binaries from identical
  SIR (should never happen; indicates a backend non-determinism).
- Corpus mismatch: the self-hosted driver disagrees with `suru ir`.
- Leak/sanitizer failure: ownership bug in the runtime or SIR adapter.
