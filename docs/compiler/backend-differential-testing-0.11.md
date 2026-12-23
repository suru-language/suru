# SURU Backend Differential Testing (0.11)

Status: complete (0.11). Harnesses, corpora, gates, and reproduction commands
for the SURU-written LLVM backend.

## 1. Harnesses

| Harness | CTest | Checks | Purpose |
|---|---|---|---|
| `scripts/check-llvm-backend.sh` | `llvm_backend` | 7 | native differential over corpus × `-O0`/`-O1`; LLVM emission validation/determinism; malformed-SIR and failure contracts; global/param shadowing regression; `--emit=sir` regression |
| `scripts/check-llvm-selfbuild.sh` | `llvm_selfbuild` | 8 | builds the compiler through the LLVM backend; SIR reproduction; ast/sem/ir/sir differentials; second-generation `.ll` fixpoint; third-generation compiler; leak check; `build/backend/record.json` |
| `scripts/check-llvm-reliability.sh` | `llvm_reliability` | 21 | leak-free driver over corpus + combined source; repeated invocations; LLVM-built executable leak check; sanitized C SIR adapter over combined SIR; failure contracts; atomic output promotion |

`scripts/build-llvm-backend.sh` orchestrates the toolchain:
`driver --emit=llvm <in.suru|.sir> [-O0|-O1]` -> `opt -passes=verify` ->
`llc -relocation-model=pic -filetype=obj` -> `cc <obj> runtime.a -o exe`.
It builds into a private temp dir and promotes the output (and optional
`--ll` artifact) only after every step succeeds.

## 2. Shared corpus

- 54 programs from `tests/selfhost/ir_corpus.txt` (examples, fixtures,
  modules, globals, text/collection/builtin coverage, and
  `tests/programs/valid/*.suru`).
- AST differential: `tests/selfhost/parser_corpus.txt` (43 programs).
- Semantic differential: `tests/selfhost/semantic_corpus.txt` (81 programs).
- Malformed SIR: 15 fixtures in `tests/selfhost/sir_invalid/*.sir`.
- Combined compiler source: deterministic concatenation of
  `compiler/selfhost/units.driver.manifest` (12,013 lines).

## 3. Native differential (M3)

For every corpus program at `-O0` and `-O1`:

1. reference: `suru build <file> -O<lvl>`;
2. new backend: `driver <file> --emit=sir` (unoptimized SIR), then
   `build-llvm-backend.sh <sir> -O<lvl>`;
3. both executables run from the repository root; stdout, exit code, and
   `:LINE:`-normalized stderr must match; the new executable runs with
   `SURU_RUNTIME_LEAK_CHECK=1`.

Result: 54 programs × 2 levels = 108/108 equivalent.

Emission validation and determinism (same corpus): double `.suru` emission is
byte-identical; `.suru` and `.sir` inputs emit identical LLVM text; every
`.ll` passes `opt -passes=verify`; `llc` object emission succeeds (54/54).

Failure contracts checked there: 15/15 malformed SIR fixtures rejected
(`invalid_sir`, exit 1); a parseable-but-unverifiable SIR rejected with exit 3
`verify_failure`; a missing input rejected with exit 1 `cannot-read`.

## 4. Self-build differential (M4)

`scripts/check-llvm-selfbuild.sh` proves the compiler built through the new
backend behaves identically to the C reference (see
`backend-bootstrap-0.11.md` for procedure and results):

- `compiler-new --emit=sir` == reference SIR on `combined.suru`;
- `--emit=ast` == `c_parser_dump`;
- `--emit=sem` == `c_semantic_dump`;
- `--emit=ir` == `suru ir`;
- `--emit=sir` == reference driver over the corpus;
- second-generation `--emit=llvm` on `combined.suru` == the `.ll` it was built
  from; a third-generation compiler matches;
- leak-free run.

## 5. Reliability and failure paths (M5)

`scripts/check-llvm-reliability.sh`:

- driver `--emit=llvm` leak-free over all 54 corpus programs, and over the
  combined compiler source; combined `--emit=sir` leak-free too;
- three repeated `--emit=llvm` invocations of `examples/functions.suru` are
  byte-identical and leak-free;
- an executable built through the LLVM backend runs leak-free with the
  expected output;
- `c_sir_sanitized --valid combined.sir` (ASan+UBSan+leak) passes over the
  full 39,999-line combined SIR;
- failure contracts: missing input (`cannot-read`, 1), 15 malformed SIR
  fixtures, unsupported opcode (`invalid_sir`, 1), type mismatch,
  invalid release, undefined global, immutable global store, bad return, bad
  signature, missing terminator (all exit 3 `verify_failure`), invalid `.suru`
  source (`invalid_source`, 1), semantic failure (`semantic_failure`, 1);
- output failures: a failed build preserves an existing output executable,
  its `--ll` artifact, and the input SIR; an unwritable output path fails
  cleanly; a successful build promotes the executable.

Sanitizer and leak-check results reduce risk but are not a formal
memory-safety guarantee.

## 6. Reproduction

```bash
./scripts/check-llvm-backend.sh          # ~15 s
./scripts/check-llvm-selfbuild.sh        # ~6.5 min (includes fixpoint)
./scripts/check-llvm-reliability.sh      # ~3 min

# direct build of a program through the new backend
LLVM_DRIVER=build/backend/driver ./scripts/build-llvm-backend.sh \
    examples/hello.suru -o /tmp/hello_ll --ll /tmp/hello.ll
```

All three are registered as CTests (`llvm_backend`, `llvm_selfbuild`,
`llvm_reliability`) with generous timeouts.

## 7. Known deviations

- SIR 1 carries no source lines, so runtime diagnostics from SIR-built and
  LLVM-built programs report line `0`; the differential normalizes `:NNN:` to
  `:LINE:`.
- The reader rejects some semantically invalid SIR before verification (the
  documented reader/verifier split), so those fixtures report `invalid_sir`
  (exit 1) rather than a verifier class.
- Performance is ~60x slower than the C reference backend; see §M6 benchmark.
