# Function Lifetime Summaries - Version 0.18

Status: implemented slice.

## Representation

- `BndSummary` in `compiler/src/ir/bounded.c` (and `bnd_sums_origins`/
  `bnd_sums_ok` in `borrowing.suru`): a symbolic origin set over `static` and
  `parameter(i)` bits plus a verified state.
- Text parameter indices are the parameters whose type is Text; a function
  with Text parameters and scalar return needs no return-origin summary (its
  body is still CFG-validated in the final pass).

## Computation

- Module pass runs inside `ir_bounded_verify` after per-function static checks,
  and at the end of the SURU `verify_module` (only in bounded mode).
- Text-returning functions are analyzed in module order; each CFG run collects
  the union of origins of values reaching `IR_RET` (projected onto the
  function's own parameter set and static). Local/iteration returns fail
  immediately (`text-return-local`); unknown origins are ignored during the
  provisional iteration and rejected in final validation.
- Monotone union iteration stops when no summary changes. The cap is derived
  from function count plus Text parameter counts (`8 + sum(1 + text params |
  Text-returning fn) + n_functions`). Exceeding the cap, or a Text-returning
  function with an empty origin set at the end, is
  `text-recursive-summary-unknown`.
- Final validation walks module functions in order with the fixed summaries
  and runs full CFG validation (calls with unknown/unverified Text-returning
  callee summaries reject `text-summary-unknown`).

## Call substitution

At a Text-returning call, the result origin tokens are the summary's static
token plus each argument's origin tokens for every parameter token in the
summary. Argument origins with unknown provenance reject `unknown-storage` in
final validation (provisional during summary iteration). This handles nested
calls, branch/multiple-origin summaries and recursive parameter chains.
