# Text Return Lifetimes - Version 0.18

Status: implemented slice. Conservative borrowed-return model for bounded
Text-returning functions.

## Valid return origins

- Static literal storage (`const.text`, immutable literal global loads).
- A Text parameter (direct return of a borrowed parameter).
- A view derived from a Text parameter (`at`), retaining the parameter origin.
- A result returned by another function with a verified borrowed-return
  summary (substituted at the call site with the actual argument origins).

A function may return different origins on different paths; the summary
records the complete set (for example static plus parameter(0)). A view
derived from a static literal is backed by static storage and valid.

## Invalid return origins

- Local stack-owned `join`/`text_of` backing bytes (`LOCAL` origin):
  `text-return-local`.
- A view derived from such local storage: `text-return-local`.
- Iteration-scoped views (`ITERATION` scope): `text-return-local`.
- Unknown provenance: `unknown-storage` / `text-summary-unknown`.
- A callee result whose origin substitutes to local stack at the call site:
  `text-return-local` at the caller (`text_call_local_escape`).

A local stack value is never promoted to a borrowed caller-owned value. The
descriptor is copied into caller-provided storage, but its backing-storage
origin stays truthful.

## Caller-owned result convention

Bounded Text-returning functions receive a hidden trailing pointer to a
caller-allocated 40-byte descriptor and return `void`. On `IR_RET` with a
Text value the callee copies the descriptor into that storage with
`suru_bounded_text_copy`; the caller binds the call result to the same
storage. No pointer to a callee-local descriptor is returned. The caller
charges 40 frame bytes per Text-returning call site; exact stack-limit
boundaries are tested (`text_return` 40 accepted / 39 rejected, C and SURU).

## Limits

Return-origin summaries are module-local and finite (`static`,
`parameter(i)`); they are recomputed at each verification stage rather than
cached across compilations. There is no owned return of stack buffers in
0.18 (no caller-provided result buffer for `join`/`text_of`).
