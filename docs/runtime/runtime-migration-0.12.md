# SURU Runtime Migration (0.12)

Status: complete (0.12). This document records the exact migrated subset,
the behavior contract, and deferred items with reasons.

## 1. Migrated functions (initial D3 set)

| Public symbol | SURU implementation | C reference fallback | Behavior |
|---|---|---|---|
| `suru_text_of_int` | `suru_rt_text_of_int` (`runtime/suru/text.suru`) | `suru_ref_text_of_int` | Signed 64-bit decimal Text, including `0`, negatives, `INT64_MIN` without positive overflow |
| `suru_text_of_bool` | `suru_rt_text_of_bool` (`runtime/suru/text.suru`) | `suru_ref_text_of_bool` | `"true"` for nonzero, `"false"` for 0 |
| `suru_text_join` | `suru_rt_text_join` (`runtime/suru/text.suru`) | `suru_ref_text_join` | Concatenation of two Text operands; null-operand cases fall back to the C reference |
| `suru_set_union` | `suru_rt_set_union_{int,bool,text}` | `suru_ref_set_union` | Union preserving left operand order then unseen right operand items; operands unchanged |
| `suru_set_intersection` | `suru_rt_set_intersection_{int,bool,text}` | `suru_ref_set_intersection` | Intersection in left operand order; operands unchanged |
| `suru_set_difference` | `suru_rt_set_difference_{int,bool,text}` | `suru_ref_set_difference` | Left-minus-right in left operand order; operands unchanged |

Typed SURU helpers exist for Int, Bool, and Text element kinds. The bridge
checks argument validity, nulls, kind mismatches, and element kinds before
choosing the SURU path; anything else falls back to the C reference function
with original arguments, preserving the exact C diagnostics and behavior.

## 2. Why this set

- Text constructors and join are pure value transforms with simple ownership
  (no borrowed input for `text_of_int`/`text_of_bool`; two borrowed inputs
  for `text_join`, retained by the bridge before entering SURU).
- Set algebra is expressible with runtime primitives already available in
  SURU (`repeat each`, `contains`, `add`, `empty Set`) and preserves the
  deterministic order semantics of the C reference.
- The initial set is deliberately small and machine-checked by
  `scripts/check-runtime-inventory.sh` against
  `docs/runtime/runtime-inventory-0.12.md`.

## 3. SURU source subset constraints

The runtime units use only: `weave` declarations with parameters and
`gives Text`/`gives List of Text`/`gives Set of ...`, `vary`/`hold`, `choose`/
`when`/`otherwise`, `repeat while`, `repeat each`, `give`, Text/List/Set
primitives, and integer arithmetic. They contain no top-level executable
statements, no module globals, no imports/modules, no I/O, no `fail_with`, no
recursion, and no calls to migrated public `suru_*` names. Helpers are named
`suru_rt_*`; these are emitted by the SURU LLVM backend as private/internal
symbols of the runtime archive.

## 4. Still in the C reference (kept for future milestones)

- All collection construction/mutation (`list`, `map`, `set_empty`, add/
  discard/at/contains), iteration lowering helpers, structural equality,
  sorted views, Text `at`/`gather`/`read`/`length`/byte length/char code, and
  all `show_*` output primitives.
- Allocation/leak accounting and platform primitives, process builtins,
  argv/environment handling, `fail_with`, and diagnostics (`runtime_platform.c`
  and `suru_runtime.c`).
- Nested/ref-kind sets and other non-Int/Bool/Text element kinds always use
  the C reference fallback. No migrated symbol is used by the C core
  internally; it calls `suru_ref_*` bodies directly.

## 5. Deferred items and reasons

| Item | Reason deferred |
|---|---|
| Text `at`, `gather`, `join` lowering helpers, sorted views | Require iterating/constructing Text or collections with runtime-internal state; current SURU primitive surface keeps these in C to avoid wide bridge audits |
| Set/list/map mutation and construction | Mutating collection parameters crosses the ownership boundary in more complex ways (COW preparation, consume semantics); kept in C until bridge ownership can be proven per-operation |
| Process I/O, `fail_with`, `read_text`, `file_exists` | Platform-dependent behavior and diagnostics; not pure value transforms |
| Nested/reference-kind set algebra | C reference handles nested element kinds and generic reference ownership; typed SURU functions cover only Int/Bool/Text |
| Recursive algorithms | The SURU subset avoids recursion for runtime code; the compiler front end does not need to specialize it |

## 6. Adding a migrated function

1. Implement it under `runtime/suru/` with a `suru_rt_*` name and add any
   helper; ensure no calls to migrated public symbols and no top-level code.
2. Add the fallback/validation logic in `runtime/runtime_bridge.c` (retain
   borrowed inputs on the SURU path only; fallback before retaining).
3. Rename the C reference body to `suru_ref_*` and keep its callers
   internal.
4. Update `docs/runtime/runtime-inventory-0.12.md` (or its successor
   inventory), the expected `suru_rt_*` list and primitive allowlist in
   `scripts/build-suru-runtime.sh`, and `scripts/check-runtime-inventory.sh`.
5. Add differential values/ownership cases to
   `tests/runtime/test_runtime_values.c` and run
   `scripts/check-runtime-differential.sh`.
