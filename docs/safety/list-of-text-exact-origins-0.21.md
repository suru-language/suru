# List of Text Exact Element Origins - Version 0.21

Status: implemented slice. Extends the whole-list element-origin union for
local bounded `List of Text` in C and SURU.

## Exact table

For each list identity (creation temp of `list.make`) the verifier keeps the
existing conservative whole-list origin union (`lorig` / origin tokens) plus,
when `n_args <= 64`, an exact table: static length and one origin bitmask per
index (`BND_LIST_ORIGIN_EXACT_MAX = 64`; SURU tokens `E<len>` and
`X<idx>_<origin>`).

- `list.make` fills the exact table from element origins when the literal
  count is at most 64; larger literals use the whole-list union fallback.
- Constant `replace` (index temp defined by `const.i64` in range) replaces
  the affected element's origin and recomputes the whole-list union so a
  replaced local origin is dropped when no surviving element has it.
- Constant `remove` shifts later element origins left, clears the last
  entry and recomputes the union.
- `append` adds the new element's origin and increments the static length
  while below 64; at/over the cap it drops exact state and falls back to the
  whole-list union (`lorig |= origin`).
- Dynamic indices, out-of-range constants, unknown lengths, loop-varying
  lengths, joining mismatched static lengths, or non-exact branches drop
  exact state and keep the conservative whole-list union.

## Compatibility with existing checks

`list.at` remains based on the whole-list union for both constant and dynamic
indices. This preserves existing escape rejections such as
`text_list_return_mix` (an element from a list that still contains a
local-origin element is rejected). Origins are only pruned when an exact
replace/remove operation proves no surviving element carries them.

Both C `bounded.c` and SURU `borrowing.suru` implement the same rules;
fixtures `text_list_exact_replace`, `text_list_exact_remove` (accepted) and
`text_list_dynamic_origin` (conservative `text-return-local`) verify parity.
