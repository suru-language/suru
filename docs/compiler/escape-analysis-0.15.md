# Escape Analysis (0.15)

Status: 0.15.0 implemented for the bounded vertical slice, extended lifetime/
region fixture coverage deferred/prototype.

## Rules enforced

A local bounded List of Int storage (stack/fixed) cannot:
- be returned from a function (`storage-escape`, including reference return
  type rejection);
- be stored into a global or another local slot (assignment/copy/alias
  rejected; `storage-escape`);
- be passed to a call or nested into another collection/operation
  (`storage-escape`/`bounded-unsupported`);
- outlive its frame or be accessed after scope/cleanup; temporary/list uses
  are limited to local bounded length/at/mutation/detach/release operations.

Any reference value without recognized bounded provenance fails
`unknown-storage`; unsupported types/ops (Text/Map/Set/other List, globals,
fail_with, non-scalar signatures) fail `bounded-unsupported`. Bounded mode
fails closed; no legacy heap fallback.

## Implementation/evidence

C verifier `compiler/src/ir/bounded.c` and SURU `escapes.suru` enforce the
rules in their respective pipelines. Source fixtures:
`tests/bounded/programs/escape_return.suru` rejected by C build
(`storage-escape`) and SURU driver (exit 3 verify_failure);
`unsupported_text.suru` rejected (`bounded-unsupported` / verify_failure);
`list_slice.suru` accepted by both; allocation probe confirms non-escaping
stack slice executes with zero wrapped heap allocations. `bounded_programs`
CTest compares both backends and verifies legacy symbols absent.

## Deferred/prototype

Region-boundary escape, global-reference lifetime, child/parent collection
lifetime and temporary-after-lifetime side-metadata fixtures and full
interprocedural escape inference are not fully implemented in source
programs; `regions.suru` provides prototype helpers and the bounded runtime
region prototype tests lifetime/destroy contracts. These are documented as
deferred rather than claimed as complete.
