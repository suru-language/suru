# Text Lifetime Verifier - Version 0.17

Status: implemented slice (prototype). Describes how lifetime/escape rules
for bounded Text are verified and validated.

## Flow

For each function, the bounded verifier runs in two ordered passes over the
function's blocks (C `bounded.c`; SURU `escapes.suru`):

1. **Discovery pass**: list temporaries/slots and capacities (0.15/0.16),
   frame accounting for `list.make`; rejects unsupported reference ops.
2. **Validation pass**: per-instruction type/kind/capacity checks and frame
   accounting for Text constructions/views; rejects escapes and unknown
   provenance.

Text provenance kinds (`static`, `stack`, `view`, `iter`) are tracked per temp
and slot in program order; `const.text` initializes `static`; loads/stores
propagate; `at` yields `view`; iteration `char_at_byte` yields `iter`; `join`
and Int/Bool `text_of` yield `stack`. See
`../safety/text-lifetime-rules-0.17.md` for the rule table.

## Lifetime checks

- Unknown provenance on any Text op -> `unknown-storage`.
- Text store to a non-compiler-local slot -> `storage-escape`.
- Retaining an `iter` view in a slot of a different known kind ->
  `storage-escape`.
- Reference/Text return -> `storage-escape`; reference parameters/calls ->
  `bounded-unsupported`.
- Collection embedding (`List of Text`) -> `bounded-unsupported`.
- Self-referential capacity growth (`join(t, ...)`) -> `text-capacity-unknown`
  through the bound cycle guard.

## Control flow

Text iteration uses compiler-generated snapshot/index/loop-variable slots.
Early exits (`leave repeat`) make the step block unreachable (or make the
exit block reachable from the body); the generic verifier's dominator
computation now ignores unreachable predecessors (matching C), so such loops
verify. `skip repeat` branches to the step block, which remains reachable.
The bounded Text provenance pass itself is an ordered single pass, not a CFG
fixed-point; lifecycle is kept simple by the single-function Text model (no
Text values cross function boundaries), and all cleanup is a no-op.

## Validation

- Program fixtures `tests/bounded/programs/text_*.suru`: valid use
  (literal/length/at/iteration/control/show/join/of/equality/rebind/global/
  chain) and invalid escapes (`text_return`, `text_view_escape`,
  `text_iter_escape`, `text_param`, `unsupported_text` (List of Text),
  `text_join_growth`) plus runtime failure (`text_index_bad`).
- `scripts/check-bounded-memory.sh` section 14 verifies C/SURU parity of
  outputs, rejection classes and exact stack-limit boundaries, plus legacy
  (non-bounded) output differential for all valid fixtures.
- Allocation wrappers and `nm` audits confirm strict binaries link no legacy
  Text/runtime symbols.
- Verifier OOM fail-closed on Text paths in both C and SURU.

## Limits

No interprocedural Text borrowing, no source regions, no full CFG lifetime
joins for arbitrary derived views; unknown/incomplete cases fail closed.
