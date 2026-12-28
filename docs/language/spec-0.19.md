# SURU Specification - Version 0.19

Status: release 0.19.0. Source syntax/keywords, type semantics, SIR 1, legacy
public runtime ABI 0.5 (84 symbols) and default legacy execution are
unchanged. Bounded `List of Text` is an opt-in (`--bounded`) strict slice
extension.

## 0.19 delta

- Fixed-capacity local `List of Text` in strict bounded mode. Lists store
  inline 40-byte bounded Text descriptors after a 16-byte `{length, capacity}`
  header (total `16 + capacity*40` bytes, 8-byte aligned; capacity policy
  `max(8, count)`, empty typed list 8). Descriptor backing bytes are never
  copied or owned by the list.
- Supported operations (existing SURU grammar): `list{...}` construction,
  `empty List of Text`, `length`, `at` (checked, copies the selected
  descriptor into a caller-owned slot), `append`, `replace`, `remove`
  (shifts remaining descriptors, decrements length, clears the vacated slot),
  `repeat each` (with `skip repeat`/`leave repeat`), and structural equality
  (`is`/`differs from`) for two bounded List of Text values. `length` is the
  descriptor count, not the scalar/byte length of an element.
- Element provenance: every stored Text value carries bounded Text origins
  compatible with 0.17/0.18: static literal/immutable global storage,
  caller-owned borrowed parameters and their derived views, verified
  borrowed-return results, and straight-line local `join`/`text_of` stack
  Text. The CFG tracks a conservative per-list union of element
  backing-storage origins; mutation and joins only grow the union, removal
  never discards an origin. Unknown provenance, iteration-scoped views
  (`storage-escape`), and loop-reused local Text construction buffers
  (`storage-escape`) are rejected. A Text descriptor extracted with `at`
  inherits the list's origin union and can participate in 0.18 borrowed Text
  calls/returns only when those origins permit (`text-return-local` when
  local or iteration origins are possible, `unknown-storage` when unknown).
- List lifetime: List of Text remains local to one function frame. Rejected:
  List of Text parameters/returns (`bounded-unsupported` / `storage-escape`),
  global List of Text (`bounded-unsupported`), nested List of Text or inside
  Map/Set/other collections (`bounded-unsupported`), and user-level
  list copy/alias (`storage-escape`). The compiler-generated iteration
  snapshot slot is allowed as an internal alias.
- Iteration values are recognized by the compiler lowering (snapshot-slot
  load operand) and are iteration-scoped: storing them into an outer Text
  binding or into a List of Text is rejected (`storage-escape`).
- CFG-based element-origin analysis in both bounded verifiers: list identity
  is the `IR_LIST_MAKE` dest temp; per-state origin unions and list value
  states are joined across reachable predecessors; a two-phase fixpoint
  (forgiving compute-only passes then a strict validation pass) avoids
  reporting errors on provisional loop states.
- Internal runtime `runtime/bounded/bounded_list_text.{c,h}` (allocation-free
  try/strict APIs for init/len/at/append/replace/remove/equal) and
  `suru_bounded_text_try_validate_full`/strict wrapper for strict UTF-8 and
  scalar-length validation of inserted/selected elements. Existing bounded
  error codes are reused (bounds, capacity exhausted, invalid capacity,
  invalid access, invalid element, invalid text/UTF-8); no public ABI change.
- Both the C reference and SURU-written LLVM backends implement the subset:
  i64 array `2 + cap*5` storage, descriptor copies via
  `suru_bounded_text_copy` (with full validation on construction),
  `suru_bounded_list_text_*` operations, descriptor-slot allocation for `at`
  (+40 frame bytes per Text-list `at`), and `suru_bounded_list_text_equal`
  for equality with no legacy retain/release or heap calls.
- 0.18 fixtures `unsupported_text.suru` and `text_borrow_list.suru` become
  valid in 0.19 (previously rejected only because Text lists were not
  supported); `text_iter_escape`, `text_join_growth`,
  `text_param_charcode` remain rejected with unchanged classes.

## Not supported / deferred in bounded mode

`List of Text` function parameters/returns; global List of Text; Map/Set or
nested collections containing List of Text; user list copy/alias; Text
collections inside elements (List of List of Text); iteration view stored in
any collection/outer binding; `char_code`/`gather`/`read` on Text lists;
mutable Text globals; dynamic capacity growth; source capacity/region/borrow
syntax; `fail_with` in bounded mode; SIR 2. Bounded mode still requires
`.suru` source and rejects SIR input.

## Scope boundaries

Implemented allocation-free slice, not a formal proof: list element origins
are a conservative union (removal/replacement keep old origins); list
iteration is compiler-generated via a snapshot slot; diagnostics reuse
existing classes (see `docs/safety/list-text-escape-analysis-0.19.md`); no
claim of complete memory safety. See `docs/safety/*-0.19.md`,
`docs/compiler/*-0.19.md`, `docs/runtime/*-0.19.md` and the final report.
