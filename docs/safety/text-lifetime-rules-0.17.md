# Text Lifetime Rules - Version 0.17

Status: implemented slice (prototype). Describes bounded Text storage
provenance and lifetime rules enforced by the C and SURU verifiers.

## Provenance kinds

Every bounded Text temp and slot carries one kind:

| Kind | Meaning | Cleanup | May be assigned to |
|---|---|---|---|
| `static` | static literal descriptor/bytes (`const.text`, global literal load) | no-op | any local Text binding |
| `stack` | function-local stack-owned buffer (`join`, `text_of` Int/Bool) | no-op (frame) | local Text binding in the same function |
| `view` | non-owning one-scalar view (`text.at`) into source bytes | no-op | local Text binding; cannot leave the function/scope holding source |
| `iter` | iteration per-character view (`text.char_at_byte`) | no-op | the iteration loop variable only |
| (none) | unknown/unprovenance | rejected (`unknown-storage`) | — |

## Rules (as implemented)

- `const.text` yields `static`. An immutable module-level `hold` Text global
  may only be initialized (`global.init`) from a `const.text` temp; its loads
  yield `static`. Mutable Text globals are rejected (`bounded-unsupported`).
- `text.at` yields `view`; `text.char_at_byte` (iteration) yields `iter`;
  `text.join` and Int/Bool `text.of` yield `stack`; Text-source `text.of`
  preserves the source kind.
- Every Text operation requires a known source kind; otherwise
  `unknown-storage` (fail closed).
- Local Text loads/stores propagate the kind; a store to a non-compiler-local
  slot is `storage-escape`.
- **Iteration-view escape rule**: storing an `iter` temp into a slot whose
  existing kind is neither empty nor `iter` is `storage-escape` ("iteration
  Text view escapes its temporary scope"). This prevents retaining a loop
  character view after the loop/iteration temp is recycled.
- **Function boundary**: returning any Text/reference value is
  `storage-escape`; functions with reference/Text parameters or calls to them
  are `bounded-unsupported`. Text cannot cross function boundaries in 0.17.
- **Collections**: List/Map/Set element types must be Int/Bool; List of Text
  and other Text collections are `bounded-unsupported`; bounded temp operands
  must not escape into non-bounded operations (`storage-escape`).
- **Cleanup**: `collection.detach`/`collection.release` on bounded Text are
  allowed only for compiler-local slots (or entry-function global slots) and
  are deterministic no-ops.

## Loop/CFG/early-exit behavior

Text iteration lowers to a hidden snapshot slot, hidden byte-index slot, and
loop-variable slot. The snapshot is stored before the loop and holds its kind
for the whole loop; the loop variable is rewritten each iteration from
`text.char_at_byte` (`iter`). `skip repeat`/`leave repeat` use the existing
loop control-flow lowering. The generic SURU verifier's dominance computation
was fixed in 0.17 to ignore unreachable predecessors (matching the C verifier),
so loops whose body always `leave`s verify correctly.

The 0.17 verifier is a single ordered pass over blocks (matching C's
`bounded.c`), not a general dataflow/lifetime graph; it fails closed on
unknown kinds but does not attempt full borrow/region inference. See
`../compiler/text-lifetime-verifier-0.17.md`; source region values, caller
regions and interprocedural Text borrowing are deferred.

## Known limits

Because Text cannot cross function boundaries, a returned view or a view
stored into an outer binding in the same function is rejected rather than
lifetime-joined; derived views that outlive their source across arbitrary
branches are not modeled with CFG joins (the ordered-pass rules and
single-kind-per-slot checks accept only straight-line/loop-local use).
Independent verification of this model is not claimed; see the final report
for the validation matrix.
