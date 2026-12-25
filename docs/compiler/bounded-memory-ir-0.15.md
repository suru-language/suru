# Bounded Memory IR and Metadata (0.15)

Status: 0.15.0; SIR 1 unchanged.

## Representation choice

SURU 0.15 uses **compiler-internal side metadata** for storage provenance,
capacity, frame lifetime and bounded-mode state. SIR 1 is not modified and no
SIR 2 is introduced for the slice:
- C: `IrModule.bounded_mode` flag plus verifier-local metadata (temp types,
  bounded temp/slot maps, frame accounting, capacity policy); no serialized
  fields.
- SURU: snapshot-global side maps (`bounded_mode`, `bnd_btemps`, `bnd_bslots`,
  `bnd_frame`) populated/checked during verification; SIR writer/reader does
  not serialize them.
- Bounded mode from `.sir` input is rejected by selfhost driver; C
  `sir-build` has no bounded provenance and stays legacy/default (no silent
  bounded claim).

## Lowering contract (slice)

Local List of Int uses LLVM stack buffer `i64[cap+2]` (header len, cap,
elements). Backends emit bounded runtime calls:
`suru_bounded_list_int_{init,len,at,append,replace,remove}`,
`suru_bounded_show_int/bool`, `suru_bounded_runtime_{init,shutdown}`.
Ownership retain/release/detach are skipped/no-op for bounded stack list
storage; scalar IR ops lower as before. C backend (`compiler/src/backend`)
and SURU backend (`compiler/selfhost/backend/llvm`) implement equivalent
lowering; both require verified bounded IR and re-verify after optimization.

## Deferred

SIR 2 versioned format/readers/differential migration policy not needed for
this slice; if future provenance cannot be represented safely in side model,
a separate ADR/migration decision is required. Bounded Text/Map/Set/nested/
region source metadata remains deferred.
