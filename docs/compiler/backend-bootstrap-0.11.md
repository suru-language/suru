# SURU Backend Bootstrap (0.11)

Status: complete (0.11). How the compiler is built through the SURU-written
LLVM backend, what is proven, and what remains C/LLVM-backed.

## 1. Levels of "self-hosting"

0.11 does not collapse these into one claim:

| Level | Meaning | Status |
|---|---|---|
| Backend written in SURU | `compiler/selfhost/backend/llvm/*.suru` emits LLVM IR text | Yes (0.11) |
| Backend built by the C backend | the first executable containing the SURU backend is built by `suru build` (C front end + C LLVM backend) | Yes (C bootstrap seed, as in 0.10) |
| Compiler built through the SURU backend | `compiler-new` is produced from SIR by the SURU-written backend (driver `--emit=llvm` -> `opt -passes=verify` -> `llc` -> `cc`) | Yes (0.11 M4) |
| Compiler that rebuilds itself through its own backend | `compiler-new --emit=llvm combined.suru` reproduces the exact `.ll` it was built from (fixpoint) | Yes (0.11 M4) |
| C-free compiler | C bootstrap, C reference backend, LLVM tools, C runtime, host linker | **No** — all remain dependencies |

## 2. Procedure

`scripts/check-llvm-selfbuild.sh` (CTest `llvm_selfbuild`, record directory
`build/backend/` by default, override with `LLVM_SELF_BUILD_DIR`):

1. Build the integrated self-hosted driver from
   `compiler/selfhost/units.driver.manifest` using the C bootstrap compiler
   (`scripts/build-selfhost.sh`).
2. Concatenate the manifest deterministically into `combined.suru`
   (`note{ unit: <path> }` headers, manifest order; 12,013 lines).
3. `driver combined.suru --emit=sir -O0` -> `combined.b0.sir` (39,999 lines);
   validated with `suru sir-verify`.
4. `LLVM_DRIVER=driver scripts/build-llvm-backend.sh combined.b0.sir
   -o compiler-new -O0 --ll combined.ll`: the SURU-written backend emits LLVM
   IR from the SIR snapshot; `opt -passes=verify`; `llc` emits the object;
   `cc` links the runtime. No C front end is involved.
5. Gates:
   - `compiler-new combined.suru --emit=sir` must equal `combined.b0.sir`
     byte-for-byte;
   - `compiler-new` differential modes on the shared corpora:
     `--emit=ast` == `c_parser_dump`, `--emit=sem` == `c_semantic_dump`,
     `--emit=ir` == `suru ir`, `--emit=sir` == reference driver;
   - `compiler-new combined.suru --emit=llvm` must equal `combined.ll`
     byte-for-byte (second-generation fixpoint);
   - a third-generation compiler linked from that `.ll` must match
     `compiler-new` output on `examples/hello.suru --emit=sir`;
   - `SURU_RUNTIME_LEAK_CHECK=1` run of `compiler-new` must be leak-free.

## 3. Results

Run on 2026-12-23 (Linux x86_64, LLVM 21.1.8, 12,013 source lines /
84,042 emitted LLVM IR lines):

- `compiler-new` reproduces reference SIR on `combined.suru`;
- all four differential modes match the C reference on the corpora;
- second-generation LLVM emit is byte-identical (fixpoint);
- third-generation compiler matches;
- leak-free (0 live allocations at shutdown).

Runtime is about 6.5 minutes for the full gate: combined `--emit=sir` ~95 s,
SIR -> LLVM ~103 s (including opt/llc/link), `compiler-new --emit=sir`
~95 s, and second-generation `--emit=llvm` ~103 s.

## 4. Provenance record

`build/backend/record.json` (written by the gate) records:

- `suru_revision`, `baseline_compiler`, `backend`, `os`, `c_compiler`,
  `llvm`, `linker`;
- `source_manifest`, `source_manifest_sha256`, `combined_source_sha256`;
- `combined_b0_sir_sha256`, `combined_ll_sha256`, `compiler_new_sha256`,
  `combined_gen2_ll_sha256`;
- `stage_handoff` — SIR handoff and LLVM-backend build path;
- `test_results`.

## 5. Leak fix during M4

The first self-built LLVM compiler reported `2 allocation(s) still live at
shutdown` (a 64-byte `SuruObject` + 20-byte text from `suru_arg_text`).
Root cause: `llvm_global_name_of` in `writer.suru` treated an unindexed
parameter/local slot as a module global when the plain name matched one
(`arg`, `file`, `level`, ...), storing the parameter into `@g_<name>` and
later releasing/nulling it, leaking the global's previous value. Fix: only
`name$idx` slots with index < 1000 resolve to globals; unindexed slots are
params/locals with their own alloca (matching the C backend). Regression:
global/param shadowing case in `scripts/check-llvm-backend.sh`. The rebuilt
compiler is leak-free on the corpus, the combined emit, and repeated runs.
