# Text Descriptor Storage - Version 0.19

Status: implemented slice. Inline descriptor storage for bounded List of Text
and the strengthened descriptor validator.

## Inline layout

The list header is two int64s (16 bytes). Each element is a
`SuruBoundedText` descriptor `{const unsigned char *bytes; long long byte_len;
long long scalar_len; long long capacity; long long kind;}` = 40 bytes,
alignment 8. Backends allocate a single entry-block `alloca i64, i64
(2 + capacity*5)` per list value: i64 indices 0/1 are header, descriptor i is
the 5-i64 span starting at index `2 + 5*i` (byte offset `16 + 40*i`).
Descriptor pointers passed to the runtime are byte/struct pointers to that
span; `llvm` struct/array types use i64 units and the runtime copies with
`memcpy` (no aliasing/alignment assumptions).

## Validation

`suru_bounded_text_try_validate_full` (new internal helper in
`bounded_text.{c,h}`) performs the existing field validation
(`byte_len <= 1 MiB`, `scalar_len <= byte_len`, kind 1..3, capacity rules)
plus a strict UTF-8 scan of `byte_len` bytes whose recomputed scalar count
must equal `scalar_len`. It returns `INVALID_UTF8` / `INVALID_TEXT`; the
strict wrapper `suru_bounded_text_validate_full` fails the process via
`suru_bounded_fail`. Every list insertion, `at`, and equality validation uses
it. Existing `try_validate` (field-only) and 0.17/0.18 Text operations keep
their semantics.

## Copied metadata

`suru_bounded_text_copy` (0.18) copies all 40 bytes, preserving `bytes`,
`byte_len`, `scalar_len`, `capacity`, `kind`; list operations never modify
backing bytes. Removal zeroing sets a descriptor slot to all zeros (never
read; length bounds exclude it).

## Frame accounting

C/SURU verifiers charge `16 + cap*40` per `list.make` and +40 per
`list.at` on List of Text (caller descriptor slot). Exact boundaries
(`text_list_empty` 336/335, `text_list_literal`/`text_list_mutate` 496/495)
agree across both backends.
