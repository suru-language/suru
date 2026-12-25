# Storage Provenance (0.15)

Status: 0.15.0 compiler-internal foundation.

## Provenance model

Reference locations carry (internally): storage class (`legacy`, `static`,
`stack`, `fixed-capacity`, `region`), capacity (fixed/region), owning frame/
function or region identity, lifetime boundary, borrow/escape eligibility and
child storage constraints. Default existing IR is `legacy`; bounded mode
requires every managed reference location to have proven non-legacy bounded
provenance in the supported slice.

## Implementation

- C: `IrModule.bounded_mode` activates `compiler/src/ir/bounded.c`
  `ir_bounded_verify`; local `List of Int` slots/temps and stack capacities
  are inferred from lowering ops; frame bytes accounted; globals/reference
  params/returns rejected for the slice.
- SURU: `compiler/selfhost/ownership/storage.suru` tracks bounded temp/slot
  maps and local-slot validation; `lifetimes.suru` implements capacity policy
  and frame budget; `regions.suru` defines provenance vocabulary and region
  capacity usage helpers; `escapes.suru` enforces use/escape rules and entry
  validation. Integrated after 0.14 ownership verification in
  `verify_function`; `bounded_mode` set from driver `--bounded`.
- SIR 1 unchanged; metadata is side model only. Bounded compilation from SIR
  is rejected; SIR 2 is not introduced.

## Current boundary

Implemented for the List of Int vertical slice (stack/fixed provenance,
non-escape), with static/region classes documented and region runtime
prototype outside source values. Full provenance propagation through nested
collections/calls/regions and serialized side metadata/SIR 2 remain deferred.
