# Borrowed Text Boundaries - Version 0.18

Status: implemented slice. Runtime boundary additions for bounded Text
function calls; no legacy public ABI change (84 symbols preserved).

## New internal runtime symbol

`runtime/bounded/bounded_text.{c,h}`:

- `int suru_bounded_text_try_copy(SuruBoundedText *dst, const SuruBoundedText *src)`
  - validates `src` (descriptor invariants), rejects a null `dst`
    (`SURU_BND_ERR_INVALID_ACCESS`), copies the 40-byte descriptor (including
    `capacity` and `kind`) or no-ops when `dst == src`; on failure the
    destination is untouched and the status is returned.
- `void suru_bounded_text_copy(SuruBoundedText *dst, const SuruBoundedText *src)`
  - strict wrapper: on failure calls `suru_bounded_fail` (canonical message,
    exit 1).

Both are allocation-free (no heap, no legacy Text construction), never copy
or free backing bytes, and are compiled only into
`libsuru-bounded-runtime.a`. The symbol is internal/non-public; the legacy
`libsuru-runtime.a` public ABI remains 84 `suru_*` symbols.

## Boundaries

- Borrowed parameters: descriptor pointer passed across the call boundary;
  the caller retains backing-storage ownership for the call duration.
- Returned descriptors: written into caller-provided storage through the
  hidden out-descriptor argument; the callee never returns a pointer to its
  own stack descriptor or backing buffer.
- No retain/release, heap allocation, or legacy Text runtime call is emitted
  on bounded Text call paths; strict binaries link only the bounded archive.
- Descriptor validation is performed by every bounded Text operation and by
  `suru_bounded_text_copy`; invalid descriptors fail closed.
- 1 MiB (`BND_TEXT_MAX_CAP`) descriptor/capacity limit and bounded error codes
  14..18 from 0.17 are unchanged.

## Audit evidence

`scripts/check-bounded-memory.sh` runs all valid Text call fixtures under
`SURU_BOUNDED_WRAP_ALLOC=1` and `--wrap=malloc/calloc/realloc/free`, audits
`nm` for legacy symbols on both C and SURU binaries, and checks the bounded
archive has no undefined heap symbols. `tests/bounded/test_bounded_runtime.c`
covers copy of static/stack/view descriptors, invalid source rejection and
null destination rejection (129 checks).
