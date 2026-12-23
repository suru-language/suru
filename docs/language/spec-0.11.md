# SURU Language Specification - Version 0.11

**Status:** Draft. Everything in `spec-0.7.md`, `spec-0.9.md`,
`modules-spec-0.8.md`, and `spec-0.10.md` remains in force.

0.11 adds **no new language surface**: no new syntax, builtins, or runtime
types. It adds a SURU-written LLVM IR backend, a `--emit=llvm` driver mode, a
differential test harness, a compiler self-build gate, memory/failure-path
coverage, and a benchmark for the new backend.

## 1. Backend architecture

The integrated self-hosted driver (`compiler/selfhost/driver/main.suru`) gains
`--emit=llvm`:

- `.sir` input: `read_text` -> `sir_read` (reject `invalid_sir`, exit 1) ->
  `verify_module` (fail `verify_failure`, exit 3) -> `opt_run(level)` ->
  `verify_module` -> `emit_llvm`.
- `.suru` input: existing real-module front end -> semantic -> lower ->
  verify -> `opt_run(level)` -> verify -> `emit_llvm`.

The backend (`compiler/selfhost/backend/llvm/`, all SURU) consumes the verified
`ir_mod_*` snapshot and prints LLVM textual IR to stdout. It emits the same
type mapping and runtime ABI as the C reference backend (`backend.c`):
`Int` -> `i64`, `Bool` -> `i1`, `Text`/`List`/`Map`/`Set` -> opaque `ptr`,
`Nothing` -> `void`; `_suru_entry` -> `main(i32, ptr)` with
`suru_runtime_init`, `suru_runtime_set_args`, and `suru_runtime_shutdown`;
`@g_<name>`/`@g_init_<name>` globals with init guards; entry-block allocas for
params/locals; retain/release ownership; `opt -passes=verify`-clean output.

Module globals use indexed slots (`name$idx`, idx < 1000); parameters and
locals are unindexed or use `$1000+`. An unindexed slot is never a module
global, even when its name matches one (same-name shadowing).

The toolchain step is external: `opt -passes=verify`, `llc
-relocation-model=pic -filetype=obj`, `cc <obj> <runtime.a> -o <exe>`, driven
by `scripts/build-llvm-backend.sh` (private temp dir, atomic promotion of the
output `.ll`/executable).

## 2. CLI and exit codes

`--emit=llvm` accepts both `.suru` and `.sir` inputs and `-O0`/`-O1`
(`-O0` default; `-O1` runs `opt_run(1)` before emission). Existing modes are
unchanged. `--emit=llvm` failure contract:

| Condition | Exit | stderr class |
|---|---|---|
| missing/unreadable input | 1 | `cannot-read` |
| malformed SIR / unsupported opcode | 1 | `invalid_sir` |
| invalid `.suru` source | 1 | `invalid_source` |
| semantic failure | 1 | `semantic_failure` |
| unverifiable IR/SIR | 3 | `verify_failure` |
| bad CLI usage / unknown emit mode | 2 | `usage: ...` / `unknown emit mode: ...` |

Diagnostics are one line on stderr; stdout carries only program output (or the
`.ll` text in LLVM mode). SIR 1 carries no line numbers, so runtime
diagnostics from SIR/LLVM-built programs use line `0`.

## 3. Verification and determinism

- Every emitted `.ll` must pass `opt -passes=verify` and `llc` object emission.
- Emission is deterministic: declared functions then `_suru_entry`; blocks in
  `ir_mod_order`; instructions in list order; string table in discovery order;
  no map iteration. Two runs are byte-identical, and `.suru`/`.sir` inputs
  emit identical LLVM text.
- `-O0`/`-O1` native differential over the 54-program corpus matches
  `suru build` (stdout, exit code, `:LINE:`-normalized stderr); new binaries
  are leak-checked.

## 4. Compiler self-build gate

`scripts/check-llvm-selfbuild.sh` (CTest `llvm_selfbuild`):

1. Driver builds `combined.suru` (deterministic manifest union) to canonical
   SIR.
2. `build-llvm-backend.sh` builds `compiler-new` from that SIR through the
   SURU-written backend (no C front end).
3. `compiler-new` reproduces reference SIR for `combined.suru` and matches
   `c_parser_dump` / `c_semantic_dump` / `suru ir` / reference driver on the
   corpora (ast/sem/ir/sir).
4. `compiler-new --emit=llvm` for `combined.suru` is byte-identical to the
   `.ll` it was built from; a third-generation compiler linked from it
   matches.
5. `SURU_RUNTIME_LEAK_CHECK=1` run is leak-free.

`build/backend/record.json` records revisions, toolchain, source/SIR/LLVM
digests, `stage_handoff`, and results.

## 5. Memory and failure paths

- `SURU_RUNTIME_LEAK_CHECK=1` over the corpus and `combined.suru` (both
  `--emit=llvm` and `--emit=sir`) is leak-free; repeated invocations are
  identical and leak-free.
- `c_sir_sanitized --valid combined.sir` (ASan+UBSan+leak) passes over the
  combined SIR.
- A failed build preserves existing output artifacts and the input SIR; an
  unwritable output path fails cleanly.
- Sanitizer/leak checks are evidence, not a formal memory-safety guarantee.

## 6. Dependencies and non-claims

Still not written in SURU (unchanged from 0.10): the C bootstrap compiler
(trust anchor), the C reference backend (`suru sir-build`), LLVM 21.1.8 tools
(`opt`, `llc`), the host C compiler/linker, and the C runtime
(`runtime/suru_runtime.c`). 0.11 is a SURU-written, self-executing backend and
a compiler that rebuilds itself through that backend; it is not a C-free
compiler and makes no full-self-hosting claim.

## 7. Performance

On the canonical compiler source (12,013 source lines -> 39,999 SIR lines ->
84,042 LLVM IR lines), the new backend takes about 80.6 s end to end (79.2 s
in LLVM IR generation, 127 ms opt verify, 1.2 s llc, 21 ms link) versus 1.33 s
for the C reference `suru sir-build -O0` on the same SIR (~60x regression,
dominated by text/collection construction in the self-hosted emitter).
`reports/bench-llvm-backend-0.11.md` records the timings, peak RSS, and a
synthetic scaling gate (100 -> 200 functions passes). This is a documented
performance limitation, not a correctness gate.

## 8. Commands

```bash
./scripts/check-llvm-backend.sh      # differential harness, 7 checks
./scripts/check-llvm-selfbuild.sh    # self-build gate, 8 checks
./scripts/check-llvm-reliability.sh  # memory/failure harness, 21 checks
./scripts/bench-llvm-backend.sh      # writes reports/bench-llvm-backend-0.11.md
```
