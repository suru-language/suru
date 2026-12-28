# Bounded Text Collections - Version 0.19

Status: implemented slice. Fixed-capacity local `List of Text` in strict
`--bounded` mode; Map/Set/nested collections containing Text remain
unsupported.

## Storage model

A List of Text value is a pointer to function-entry storage with a 16-byte
header `{int64 length, int64 capacity}` followed by `capacity` inline
`SuruBoundedText` descriptors (40 bytes, align 8). Total frame charge is
`16 + capacity*40` bytes with checked arithmetic; capacity policy is
`max(8, element_count)` for literals and 8 for typed empty lists, capped at
1,048,576. The list owns only its descriptor storage; backing Text bytes are
owned by their original storage (static literal, caller parameter frame,
callee/local stack buffer, etc.).

## Descriptor validation

Before insertion (`list.make` elements, runtime `init`, `append`, `replace`)
and on selected elements (`at`, `equal`), descriptors are validated by
`suru_bounded_text_try_validate_full` (field/kind/capacity invariants plus
strict UTF-8 scan and recomputed scalar count == `scalar_len`). Invalid
descriptors reject with existing bounded runtime errors (`invalid text
value`/`invalid UTF-8 text`) and never mutate the list.

## Runtime operations

`runtime/bounded/bounded_list_text.{c,h}` provides try/strict APIs for init,
length, at (copy into caller descriptor slot), append, replace, remove
(shift + clear vacated slot + length update), and equality (byte-length-aware
element comparison). Failures preserve prior contents/length; `try_init`
validates every element before writing. No malloc/calloc/realloc/free or
legacy List/Text runtime calls are used.

## Boundaries

List of Text is single-function local in 0.19. Parameters/returns, globals,
nesting inside Map/Set/another collection, and user copy/alias are rejected.
Text values extracted with `at` may be used with the 0.18 borrowed Text
function ABI and returned only when their backing origins permit. See
`list-text-ownership-0.19.md`, `list-text-lifetimes-0.19.md`,
`list-element-provenance-0.19.md`, `list-text-escape-analysis-0.19.md`,
`../compiler/bounded-text-list-ir-0.19.md`,
`../runtime/bounded-list-text-0.19.md`.
