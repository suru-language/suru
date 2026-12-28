# List Element Provenance - Version 0.19

Status: implemented slice. Conservative per-list element backing-origin
tracking in both bounded verifiers.

## Representation

- List identity = the `IR_LIST_MAKE` dest temp (stable across CFG iterations
  and aliases).
- Each CFG state maps list id -> origin union (bits `static`, `local`,
  `parameter(i)`, `unknown`) and maps each list temp/slot -> `@<id>` value
  state (present/absent/maybe-uninitialized/unknown).
- Origin union is monotone: construction unions element origins; append and
  replace union the new element origins with prior ones; remove keeps the
  union (conservative); joins union both origin maps and value states.
- `at` returns a Text state with the list's origin union (empty/unknown
  origin -> `unknown-storage` in validation). `list.make`/`append`/`replace`
  reject unknown element origins (`unknown-storage`), iteration-scoped
  elements and loop-reused local buffers (`storage-escape`).
- Index provenance is therefore a conservative union of every possible
  element regardless of static/dynamic index; it never claims a longer
  lifetime than any earlier/possible element.

## Elements accepted

Static literals, immutable Text globals (`static`), borrowed Text parameters
(`parameter(i)`), parameter-derived views (same origin), verified nested
call results (substituted origins), and straight-line local stack Text
(`local`). Dynamic origins (param-derived) cannot be used in `join` per
0.18 capacity rules if the element itself is a join operand; storing a
parameter into a list is allowed.

## Where origins are consumed

- Returning an extracted element projects the origin union into the 0.18
  function summary (`static`/`parameter(i)`); `local`/iteration ->
  `text-return-local`, unknown -> `unknown-storage`.
- Passing an extracted element to a Text function validates the same origin
  union as a borrowed argument.
- Equality/list length require known list state but do not require specific
  backing origins beyond rejecting unknown origins (conservative).

## Limits

No per-element table or index-sensitive precision; mutation never shrinks
the union; list copies unsupported (aliases handled via list identity and
the compiler snapshot slot).
