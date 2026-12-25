# SURU Features - Version 0.15

Status: 0.15.0 implementation complete; release tag requires explicit
approval.

| Area | Status | Evidence / limits |
|---|---|---|
| Bounded-memory ADR | Done | 2026-12-25 ADR (no heap/GC strict path, four sources, transition) |
| Static storage | Documented/deferred source | docs/safety/storage-classes-0.15.md; source bounded static values/Text deferred |
| Bounded stack storage | Implemented slice | LLVM stack `i64[cap+2]` local bounded List of Int; frame accounting/limit; escape rejection |
| Fixed-capacity storage | Implemented prototype | bounded List of Int capacity/bounds checks, failed mutation preserves data; capacity policy max(8,N) prototype |
| Caller-supplied region | Prototype | C runtime init/aligned alloc/exhaustion/lifetime/reset/destroy/reuse + units tests; not source-exposed |
| Ownership/provenance verifier | Done slice | C `ir_bounded_verify` + SURU storage/lifetimes/regions/escapes modules; integrated with 0.14 verifier; escape/unsupported rejections |
| Escape analysis | Done slice / partial fixtures | return/store/global/call/unsupported rejection C+SURU; region/nested side fixtures deferred |
| Verifier OOM fail-closed | Done | C checked allocators + injection 0..10 `verification-oom`; SURU env injected controlled nonzero/no acceptance; C class vs SURU generic exit limitation |
| First bounded runtime slice | Done | malloc-free `libsuru-bounded-runtime.a`, C and SURU backend `--bounded` List of Int slice, native tests |
| Capacity/exhaustion | Done | exact/+1/empty/corrupt/overflow/bounds/region exhaustion tests; deterministic exit/message; existing elements preserved in try API and prior output |
| Prohibited-allocation audit | Done (linked path) | allocation wrappers active + nm audits no heap symbols in bounded archive, no legacy runtime symbols in strict executables; startup/libc outside guard documented |
| Legacy transition | Done compatibility | default 0.14 RC/COW runtime/ABI preserved; `--bounded` separate archive/no fallback; categorization docs |
| Backend integration | Done slice | SURU LLVM backend + C reference backend bounded lowering; opt verify/llc/native; fixed scalar signature/call constraints; legacy path unchanged |
| Sanitizers/failure injection | Done | bounded runtime ASan/UBSan; verifier OOM injection; existing 0.14 sanitizer/leak/failure suites green |
| Documentation | Done | spec/features, safety/compiler/runtime docs, ADR, inventory, README/CHANGELOG/AGENTS/roadmap, final report |
| Full regression/baselines | Done | clean build 0 warnings; full CTest **49/49 passed** (656.48 s) including `bounded_runtime`/`bounded_programs`; historical tags v0.1.0–v0.14.0 unchanged and prior baselines preserved; v0.15 tag pending explicit approval |

Not claimed: full allocation-free language, bounded Text/Map/Set/nested/
global/region source execution, formal proof, SIR 2, user capacity/region
syntax, removal of C/bootstrap/platform/LLVM, complete memory safety/security.
