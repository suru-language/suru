# Static Storage (0.16)

Status: 0.16.0 first bounded static scalar slice implemented; static Text/
collections deferred.

## Supported globals

Module-level `hold`/`vary` Int and Bool globals in bounded mode:
- LLVM static global: Int i64 align 8 (8 bytes); Bool i1 align 1 (1 byte);
  no heap allocation/initialization runtime guard/legacy global runtime.
- Deterministic initialization: all `global.init` occur in `_suru_entry`
  entry block in declaration order, before any call/global read/store;
  duplicate/out-of-order/non-entry/conditional initialization rejected
  (`invalid-global-init`, `storage-order-violation`); initializer type must
  match; scalar constant/expression lowering allowed; reference/Text/
  collection/non-scalar globals rejected `bounded-unsupported`.
- `hold` immutable: global store rejected by semantic analysis and bounded
  verifier/backend (`invalid-global-store`); `vary` mutable scalar assignment
  from entry/functions after initialization allowed, type-checked.
- Reads in functions assume entry initialization occurred before call
  (enforced ordering); program-lifetime validity; shutdown needs no dynamic
  destroy/heap cleanup for scalar statics.
- Existing source declaration syntax/`hold`/`vary` semantics unchanged;
  default legacy path unchanged.

## Tests/evidence

`tests/bounded/programs/globals_scalars.suru` (Int/Bool hold/vary, function
mutation/access) passes C and SURU backends, allocation wrappers active, nm
audit no legacy runtime/global-guard symbols; `global_order_bad.suru`
rejected `storage-order-violation` both C/SURU structured; 
`global_ref_unsupported.suru` rejected `bounded-unsupported` both.

## Deferred

Static Text/constants pools, collection globals, multi-module global
references beyond existing loader support, runtime shutdown dependency-order
for managed statics (no managed statics supported), source-level explicit
storage classes.
