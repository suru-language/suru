# Text Escape Rules - Version 0.18

Status: implemented slice. The bounded Text escape/class rules in 0.18:

| Source pattern | Class |
|---|---|
| Returning local stack `join`/`text_of` Text | `text-return-local` |
| Returning a view of local stack Text or an iteration-scoped view | `text-return-local` |
| Caller returns a result whose origin is the caller's local stack (through a callee) | `text-return-local` |
| Storing a borrowed parameter-derived Text in a collection | `text-borrow-escape` |
| Unsupported Text operation on a borrowed parameter (`char_code`/`gather`/`read`) | `text-borrow-invalid` |
| Load of a possibly-uninitialized Text binding; CFG analysis non-convergence | `text-lifetime-conflict` |
| Call with Text involvement to missing/unverified callee summary | `text-summary-unknown` |
| Recursive summary exceeds bound or a Text-returning function has no established origin | `text-recursive-summary-unknown` |
| Text operation on unknown provenance | `unknown-storage` |
| Iteration view stored into an outer non-iteration slot; stack escape into unsupported storage | `storage-escape` |
| Text collections/generic unsupported features; mutable Text globals; non-Text reference signatures | `bounded-unsupported` |
| `join` with a borrowed/unknown-bound operand | `text-capacity-unknown` |
| Verifier allocation failure | `verification-oom` |

Existing 0.17 classes remain where the corresponding program is still rejected
(`text_iter_escape` -> `storage-escape`, `text_join_growth` ->
`text-capacity-unknown`, `unsupported_text` -> `bounded-unsupported`,
`global_ref_unsupported` -> `bounded-unsupported`). Fixtures that became valid
in 0.18 (`text_param`, `text_call_param_order`, `text_call_ret_order`,
`text_return`, `text_view_escape`) are tested as valid programs with C/SURU
output parity and legacy differential.

Evidence: `scripts/check-bounded-memory.sh` sections 14-15 assert C/SURU class
and acceptance parity over all valid and invalid fixtures; the final report
lists the exact fixture mapping.
