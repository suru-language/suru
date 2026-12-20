# SURU Language Specification - Version 0.10

**Status:** Draft. Everything in `spec-0.7.md`, `spec-0.9.md`,
`modules-spec-0.8.md` remains in force.

0.10 adds reproducible self-recompilation (bootstrap). The language itself is
unchanged; this document describes the bootstrap architecture, verification
gates, and C/LLVM backend dependencies.

## 1. Bootstrap overview

The bootstrap proves that the SURU front/middle end (lexer, parser, semantic
analyzer, IR lowerer, verifier, optimizer, SIR emitter) can recompile
itself without the C front end. It produces three executable generations:

| Generation | Built by | Role |
|---|---|---|
| B0 | C bootstrap compiler (`suru build`) | Seed — establishes the trust anchor |
| B1 | `suru sir-build` from B0 SIR | First self-hosting generation |
| B2 | `suru sir-build` from B1 SIR | Second self-hosting generation; must equal B1 |

The pipeline for B1/B2 is **always** SIR-driven:

    source.suru → suru --emit=sir → canonical SIR
              → suru sir-verify → (SIR type checks)
              → optimizer (optional, -O1)
              → suru sir-verify → (post-optimize SIR checks)
              → suru sir-build → executable

`suru sir-build` reads SIR, runs the C/LLVM backend adapter, and links the
runtime. It **never** invokes the C SURU front end.

## 2. Bootstrap inputs

The canonical bootstrap source is the deterministic concatenation of
`compiler/selfhost/units.driver.manifest`, in manifest order, with a
`note{ unit: <path> }` header for each unit. The concatenation is
deterministic (manifest order, no duplicates, no extra blank lines between
units) so every run produces byte-identical `combined.suru` at
`build/bootstrap/combined.suru`.

The manifest is versioned in git and is part of the reproducibility record.

## 3. Bootstrap gates

All gates must pass before B2 is considered valid:

### G1. B0 → B1 → B2 SIR equality

    B0 SIR == B1 SIR == B2 SIR  (byte-identical, same SHA-256)

This proves the SURU front/middle end is deterministic and self-consistent.

### G2. B1/B2 executable fixpoint

    SHA-256(B1) == SHA-256(B2)

This proves B1 produces a byte-identical executable when rebuilding from the
same SIR. Note: B0 differs from B1/B2 by design (C vs SURU codegen).

### G3. B1/B2 corpus differential

For every corpus program, `B1 --emit=ir` == `suru ir` and `B2 --emit=ir` ==
`suru ir` (byte-identical). This proves the self-hosted driver behaves
identically to the C bootstrap compiler on real programs.

### G4. Cross-generation reproducibility

Running the bootstrap script twice in isolation (same source, same manifest,
same environment) produces byte-identical B0/B1/B2 SIR and B1/B2
executables. Proven by the check harness running the pipeline twice at the
same path and comparing digests.

### G5. Memory safety

- Leak-checked B2 pass over corpus programs (`SURU_RUNTIME_LEAK_CHECK=1`).
- C SIR adapter (ASan+UBSan+leak detection) over the full 31K-line B1 SIR
  (`build/tests/c_sir_sanitized --valid build/bootstrap/combined.b1.sir`).

## 4. C/LLVM backend dependency

The `suru sir-build` command (the SIR → executable handoff) is implemented
in C/LLVM and is **not** self-hosted. The bootstrap proves the SURU
front/middle end reproduces itself; the backend remains a C/LLVM component.

The self-hosting roadmap (stage 9, not yet started) would address the backend.

## 5. Record

After a successful bootstrap, `build/bootstrap/record.json` contains:

```json
{
  "suru_revision": "v0.10.0-N-gHASH",
  "baseline_compiler": "suru 0.10.0",
  "bootstrap_generation": "B0-B1-B2",
  "stage_handoff": "B0/B1/B2 emit SIR via self-hosted driver; B1/B2 built by suru sir-build (C backend adapter, no C front end)",
  "source_manifest": "compiler/selfhost/units.driver.manifest",
  "source_manifest_sha256": "<sha256>",
  "combined_b0_sir_sha256": "<sha256>",
  "combined_b1_sir_sha256": "<sha256>",
  "combined_b2_sir_sha256": "<sha256>",
  "b0_executable_sha256": "<sha256>",
  "b1_executable_sha256": "<sha256>",
  "b2_executable_sha256": "<sha256>"
}
```
