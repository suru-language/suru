# SURU Features - Version 0.14

Status: 0.14.0 implementation complete; release tag requires explicit
approval.

## 0.14 feature matrix

| Area | Status | Evidence / limits |
|---|---|---|
| Formal safety specification | Done | `docs/safety/memory-safety-specification-0.14.md`, terminology, guarantees/non-guarantees, enforcement layers |
| Memory-management architecture ADR | Done | A–E comparison, hybrid E selected: RC+COW retained + static ownership verification + unsafe boundaries + debug assertions |
| Ownership/lifetime/borrow model | Done (foundation) | `ownership-model-0.14.md`, `borrowing-and-lifetimes-0.14.md`; borrowed checking via compiler-internal contract overlay only |
| Invariants mapping | Done | 12 invariants mapped to rules/mechanism/evidence (`memory-safety-invariants-0.14.md`) |
| Unsafe boundary audit | Done | `unsafe-boundaries-0.14.md`, runtime-memory-model/lifecycle docs; cyclic C API graphs outside model, equality unchanged |
| SURU ownership verifier | Done | `compiler/selfhost/ownership/{model,classify,control_flow,driver}.suru`, integrated in `verify_function`; 54 corpus accepted; fixtures rejected |
| C parity ownership verifier | Done | `compiler/src/ir/ownership.c`, integrated at end of `ir_verify`; `IrOwnershipContract` overlay; same canonical classes |
| Pipeline/backend enforcement | Done | Ownership pass runs after existing checks, before/after optimization; optimizer releases dead folded ref temps; backend paths require verified IR |
| Ownership fixtures | Done | 2 valid + 10 invalid SIR fixtures, `contracts.txt`, `ownership_expected.txt`; C/SURU agreement via `check-ownership-verify.sh` (CTest `ownership_verify`) |
| Diagnostics | Partial | C includes function/block/line/location/expected/actual; SURU harness records class only (documented limitation) |
| Runtime validation | Done | Null/kind checks for Text/access ops, gather/join/fail_with/file_exists, prepare_mutation collection check; growth/alloc overflow guards; public ABI unchanged |
| Diagnostic lifecycle registry | Done (debug-only) | `SURU_RUNTIME_DEBUG` live-object registry; dead retain/release tests in `runtime_debug`; not production guarantee |
| Runtime stress/failure tests | Done | `runtime_safety` (ASan+UBSan, large values, COW/nested, repeated execution, allocation failure, OOB/invalid, re-init/shutdown); `runtime_debug` |
| Sanitizers/leaks/differential | Done | existing `runtime_values` 803 checks, `runtime_differential` 39 checks, sanitized C layers, bootstrap link, leak checks remain green |
| Documentation | Done | spec/features, safety docs, compiler/runtime docs, updated inventory, ADR, README/CHANGELOG/roadmap/AGENTS; final report 22 sections |
| Performance measurements | Done | `reports/bench-ownership-0.14.md` + docs; verifier overhead measured; no checks removed for speed |
| Full regression/baselines | Done | clean build 0 warnings; full CTest **47/47 passed** (710.93 s), including new `ownership_verify`, `runtime_safety`, `runtime_debug`; historical tags v0.1.0–v0.13.0 unchanged and previous baselines preserved; tag v0.14.0 only after explicit approval |

## Not claimed

Complete memory safety, formal proof, C-free runtime/compiler, full
Rust-style borrow checking, cycle support, portable C runtime verification,
universal C runtime/platform safety, or leaving C runtime/platform behind in
0.14.
