# Bounded Collections (0.16)

Status: 0.16.0. Internal bounded runtime archive (`libsuru-bounded-runtime.a`)
allocation-free; public legacy ABI 0.5/84 symbols unchanged.

## List of Int and List of Bool

Layout `i64 hdr[2]={len,cap}` followed by `i64 data[cap]`; element size 8,
alignment 8; capacity `max(8, literal count)`/empty 8; max capacity guard
1048576; no heap growth/rebuild. Shared internal header/capacity/bounds
validation helpers in `runtime/bounded/bounded_runtime.c`; typed APIs:

- Int (`suru_bounded_list_int_{try_,}{init,len,at,replace,append,remove}`)
  unchanged 0.15 behavior.
- Bool (`suru_bounded_list_bool_{try_,}{init,len,at,replace,append,remove}`):
  canonical 0/1 i64 elements; try APIs reject non-0/1 values/contents with
  `SURU_BND_ERR_INVALID_ELEMENT`; strict wrappers call `suru_bounded_fail`
  canonical exit; failed operations preserve prior data/length; bounds/
  capacity validated before writes.
- Error mapping adds `bounded runtime: invalid collection element\n`;
  existing canonical errors unchanged.

## Backends/tests tied to collection semantics

C and SURU LLVM backends lower Bool literals/empty/at/len/append/replace/
remove via bounded Bool helpers with zext/trunc and stack headers; Int paths
preserved. `bounded_runtime` unit tests cover Bool Int regression capacity/
bounds/invalid-element/failed-mutation/recovery edge cases under ASan/UBSan;
`bounded_programs` validates Bool slice/capacity output/exit/static messages
through both backends with allocation wrappers and nm legacy-symbol audits.
No Text/Map/Set/List of List/reference-containing bounded collections in 0.16;
strict mode rejects them.
