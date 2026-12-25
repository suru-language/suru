# Ownership/Region Verifier (0.15)

Status: 0.15.0 foundation.

## Components

- Existing 0.14 C ownership verifier (`compiler/src/ir/ownership.c`) and
  SURU units (`compiler/selfhost/ownership/{model,classify,control_flow}.suru`)
  remain integrated in `ir_verify`/`verify_function`.
- New C bounded verifier: `compiler/src/ir/bounded.c`
  (`ir_bounded_verify`), invoked from `ir_verify` when `IrModule.bounded_mode`
  is set (C `suru build/run --bounded`).
- New SURU modules: `storage.suru`, `lifetimes.suru`, `regions.suru`,
  `escapes.suru`; `bnd_verify_function` runs after ownership verification in
  `verify_function` when `bounded_mode` is true (selfhost driver `--bounded`).
- Metadata is compiler-internal: C `IrModule.bounded_mode` side flag and
  verifier state; SURU snapshot globals/maps; no SIR 1 format change. SIR
  input in bounded mode is rejected (no provenance metadata in SIR 1).

## Implemented bounded slice rules

- Support scalar Int/Bool functions/ops, local fixed-capacity List of Int
  construction (`list.make` literal/empty), bounds-checked `at`, capacity-
  checked append/replace/remove, bounded length, `show` Int/Bool.
- Assign local list slots/temps stack/fixed provenance; capacity prototype
  `max(8, literal count)`; account frame bytes (`(cap+2)*8`) with overflow
  check and stack limit (C env `SURU_BOUNDED_STACK_LIMIT_BYTES`, default
  1 MiB; SURU fixed 1 MiB).
- Escape/unsupported rejection: reference params/returns, globals, returns of
  list temp, storing list into non-local/another slot/global/nested, passing
  list to calls, unsupported reference types/ops, and unknown slot provenance
  fail closed (`storage-escape`, `bounded-unsupported`, `unknown-storage`).
- C verifier `bounded-unsupported`/`storage-escape` etc integrated with
  existing ownership class diagnostics; SURU sets `vfy_class` internally;
  selfhost driver stage protocol prints `verify_failure` exit 3 (existing
  compatibility contract).
- Backend requires verified IR; optimizer output re-verified; bounded mode
  has no hidden legacy allocator fallback.

## Fail-closed allocation handling

C ownership verifier wraps allocations with checked wrappers; injected
failure (`SURU_VERIFY_FAIL_ALLOC_AFTER=N`) sets own_oom and rejects with
`verification-oom`, freeing partial allocations. C bounded verifier checks
its ttype/btemp/slot allocations and returns `verification-oom`. SURU
verifier relies on checked runtime allocation; injected failure
(`SURU_TEST_ALLOC_FAIL_AFTER=N` env hook in legacy runtime init) terminates
controlled non-zero without accepting output; this is documented as a
limitation vs C class detail. Tests in `scripts/check-bounded-memory.sh`
cover C fail-after 0..10 and SURU fail-after 0.

## Limitations

C/SURU verifier source class agreement is tested for bounded source
accept/reject fixtures; SURU stage output is generic `verify_failure` not the
specific class. Full provenance/region side-model fixture suite and full
interprocedural lifetime inference remain deferred/prototype; see
`ownership-region-verifier` matrix in final report.
