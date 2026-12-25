# SURU Features - Version 0.16

Status: 0.16.0 implementation complete; release tag requires explicit
approval.

| Area | Status | Evidence / limits |
|---|---|---|
| List of Int regression | Preserved | 0.15 slice tests/programs unchanged; C/SURU backends; allocation wrappers/nm audits |
| List of Bool | Implemented bounded slice | `bounded_runtime` unit tests; `bounded_programs` C/SURU slice and capacity tests; canonical 0/1 i64 storage; invalid element rejection; no heap |
| Bounded global Int/Bool | Implemented slice | static LLVM globals (Int 8 bytes align8, Bool 1 byte align1); `globals_scalars.suru` C/SURU parity; immutable hold/mutable vary; order/type/ref-global rejection; no legacy global guards |
| Capacity/exhaustion | Done | Bool/Int exact cap/+1/empty/invalid element/failed mutation preserves data; checked arithmetic/frame limit tests |
| Storage provenance | Expanded slice | C `bounded.c` + SURU storage/lifetimes/regions/escapes modules; stack/fixed/static classification; unknown rejected |
| Lifetime/escape analysis | Expanded slice | branches/loops/early paths/global/order/call/return/escape rejections; source fixtures and side design; full region/child side fixture suite deferred |
| Stack-limit config | Unified | default 1 MiB, CLI `--bounded-stack-limit` both pipelines; invalid-range/nonnumeric; exact/limit-1 tests; C-only env removed |
| C/SURU verifier parity | Improved | class parity tests escape/unsupported/global order/global ref; structured SURU `--diagnostics=structured`; default `verify_failure` preserved; detailed field parity partial |
| Verifier OOM fail-closed | Done | C fail-after loop `verification-oom`; SURU `SURU_VERIFIER_MODE=1` structured `verification-oom` nonzero/no output |
| Backend support | Done slice | C and SURU LLVM backends Bool lists/globals; opt verify/llc/native parity; legacy LLVM output unchanged |
| Allocation-free audit | Done supported paths | wrappers active on Bool/global/slice/capacity/bounds paths; nm audits bounded archive no heap symbols and strict bins no legacy symbols; startup/libc outside guard documented |
| Legacy compatibility | Preserved | default RC/COW runtime/ABI 84 symbols; SIR 1 legacy; bounded SIR rejected; historical tags/baselines preserved |
| Docs/release | Prepared | spec/features, safety/compiler/runtime 0.16 docs, ADR, inventory, README/CHANGELOG/AGENTS/roadmap, final report; clean build 0 warnings, full CTest **49/49 passed** (1106.51 s); historical tags v0.1.0–v0.15.0 preserved; tag v0.16.0 pending explicit approval |

Not claimed: bounded Text/Map/Set/nested/global collections/region source
values, full borrow inference, SIR 2, formal proof, complete memory safety.
