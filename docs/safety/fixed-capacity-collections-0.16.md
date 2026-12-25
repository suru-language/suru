# Fixed-Capacity Collections (0.16)

Status: 0.16.0 List of Int preserved + List of Bool implemented.

## Representation/infrastructure

Both primitive lists use bounded storage `i64 hdr[2]={len,cap}` + `i64
data[cap]`, element size 8/alignment 8, capacity `max(8, literal count)`/
empty 8. Bool elements canonical i64 0/1:
- Compiler/backend validate element types strictly: List of Bool accepts
  Bool args/results (zext i1->i64 on init/append/replace, trunc i64->i1 on
  at); no Int/Bool mixing.
- Shared internal header/capacity/bounds validation helpers in
  `runtime/bounded/bounded_runtime.c`; typed Int/Bool APIs remain separate
  and testable.
- New `SURU_BND_ERR_INVALID_ELEMENT`; Bool try init/append/replace/at reject
  non-0/1 values/contents; canonical failure message.
- All mutations check bounds/capacity before writes; try APIs preserve
  data/length on failure; strict generated wrappers call bounded_fail
  canonical error and exit 1; no realloc/heap/exhaustion recovery corruption.

## Operations

List of Int: unchanged 0.15 behavior regression-tested.
List of Bool: literal/empty construction, length, checked at, append,
replace, remove; capacity exhaustion; invalid element/type handling; failed
operation preserves prior contents; deterministic stack cleanup.

## Tests

`bounded_runtime` extends Bool cases: init/len/at true/false, negative/len
bounds, append false, reject non-canonical append/replace/init, preserve
length/elements after failure, replace, remove shift, fill exact cap +1,
empty cap; ASan/UBSan. `bounded_programs`: Bool slice expected output and
Bool capacity failure output/exit/message through C and SURU backends with
allocation wrappers active and nm legacy-symbol audit. List Int tests remain
green.

## Deferred

List of Text/List of List, Map, Set and any reference-containing collection
remain rejected `bounded-unsupported`; no automatic growth/legacy allocation.
