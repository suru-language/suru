# Region Lifecycle (0.15)

Status: 0.15.0 caller-supplied region prototype implemented in the bounded
runtime C boundary; source-language regions deferred.

## Prototype model

`SuruBoundedRegion` fields: `base`, `capacity`, `used`, `align`, `alive`.
The caller owns and supplies a bounded storage block; the region never
allocates outside it and never calls heap allocators.

Operations and contracts (`runtime/bounded/bounded_runtime.c`):
- `init(region, base, capacity, align)`: validates non-null base, power-of-
  two alignment, aligned base; initializes used=0/alive=1; returns error code
  on invalid/alignment.
- `alloc(region, size, align, out)`: validates alive/lifetime, alignment,
  checked aligned start + size arithmetic, capacity; on exhaustion returns
  `SURU_BND_ERR_REGION_EXHAUSTED`, sets out=NULL and leaves region used
  unchanged; failure cannot overflow adjacent storage.
- `reset`: validates alive, used=0 (reuse).
- `destroy`: validates alive, alive=0, used=0; double destroy/access after
  destroy returns lifetime/invalid-access errors.
- `validate`: checks base/alive/alignment/used<=capacity.

No raw region pointers are exposed to: safe SURU source. Compiler-side
`regions.suru` defines provenance vocabulary (`static`, `stack`,
`fixed-capacity`, `region`, `legacy`) and usage checks for future/side
metadata validation.

## Tests

`tests/bounded/test_bounded_runtime.c` covers init/validate/alignment, aligned
alloc, second alloc, exhaustion preserving caller state, reset/reuse, exact
full capacity rejection, destroy/use-after-destroy/double-destroy, null base,
invalid alignment and unaligned base. ASan/UBSan run via CTest
`bounded_runtime`.

## Deferred/not guaranteed

Source-language region acquisition/escape analysis and nested parent/child
region lifetime in compiled source; region acquisition/allocation failure
injection beyond unit-level capacity/alignment error tests; future user-facing
capacity/region syntax requires separate design approval.
