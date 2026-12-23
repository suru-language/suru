# SURU Feature Matrix - Version 0.11

Everything in `features-0.10.md` is retained. 0.11 adds no language features;
it adds a SURU-written LLVM IR backend and the gates that validate it.

## LLVM backend (SURU-written)

| Feature | Status | Notes |
|---|---|---|
| LLVM IR emitter in SURU | Done | `compiler/selfhost/backend/llvm/` (9 units, 2,246 lines); emits textual `.ll` from verified `ir_mod_*` |
| Driver `--emit=llvm` (`.suru` and `.sir`) | Done | SIR input: read -> verify -> opt -> verify -> emit; `.suru` input runs the full front end |
| Type mapping parity with C backend | Done | `Int`->`i64`, `Bool`->`i1`, `Text`/`List`/`Map`/`Set`->`ptr`, `Nothing`->`void` |
| Runtime ABI parity | Done | Same `suru_*` calls, ownership, globals, guards, key/value pairs, line 0 |
| Complete SIR 1 opcode coverage | Done | Every opcode in `docs/ir/sir-interchange-1.md` §4 implemented; none ignored |
| Native differential (54 programs x `-O0`/`-O1`) | Done | 108/108 match `suru build` (stdout, exit, `:LINE:`-normalized stderr); new binaries leak-checked |
| `opt -passes=verify` + `llc` on every emitted `.ll` | Done | 54/54 corpus; combined compiler `.ll` too |
| Deterministic emission | Done | Double emit byte-identical; `.suru` and `.sir` inputs identical |
| Global/param same-name shadowing | Done | Unindexed param/local slots never alias `@g_<name>`; regression test added |
| Compiler built through the LLVM backend | Done | `compiler-new` built from combined SIR by the SURU backend (no C front end) |
| Compiler reproduction of reference SIR | Done | `compiler-new --emit=sir combined.suru` == reference SIR |
| Driver differential modes (ast/sem/ir/sir) | Done | `compiler-new` matches `c_parser_dump`, `c_semantic_dump`, `suru ir`, reference driver |
| Second-generation LLVM fixpoint | Done | `compiler-new --emit=llvm combined.suru` == the `.ll` it was built from |
| Third-generation compiler | Done | Linked from reproduced `.ll`; matches output |
| Leak-free backend runs | Done | `SURU_RUNTIME_LEAK_CHECK=1` over corpus, combined source, repeated runs, built executables |
| Sanitized C SIR adapter over combined SIR | Done | `c_sir_sanitized --valid` (ASan+UBSan+leak) |
| Failure contracts (input/SIR/IR/source) | Done | exit codes 1/2/3 with one-line classes; atomic output preservation |
| Benchmark + scaling gate | Done | `reports/bench-llvm-backend-0.11.md`; documented ~60x regression vs C backend |
| Differential harness | Done | `scripts/check-llvm-backend.sh` (CTest `llvm_backend`) |
| Self-build gate + record | Done | `scripts/check-llvm-selfbuild.sh` (CTest `llvm_selfbuild`, `build/backend/record.json`) |
| Reliability/failure harness | Done | `scripts/check-llvm-reliability.sh` (CTest `llvm_reliability`, 21 checks) |
| Backend docs | Done | architecture, LLVM IR generation, type mapping, runtime ABI, bootstrap, differential testing, dependencies |

## Still C/LLVM-backed (unchanged from 0.10)

| Component | Status |
|---|---|
| C bootstrap compiler (`suru`) | Trust anchor; builds the driver |
| C reference backend (`backend.c` + `suru sir-build`) | Reference implementation and fallback |
| LLVM 21.1.8 tools (`opt`, `llc`) | Verification and object emission |
| Host C compiler / linker and C runtime | Link + program runtime |
| Full self-hosting (C-free compiler) | Not claimed; C dependencies remain |
