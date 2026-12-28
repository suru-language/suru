# List of Text Escape Analysis - Version 0.19

Status: implemented slice. Escape/lifetime rejections for bounded List of
Text. Diagnostics reuse established classes (no new `text-list-*` classes):

| Pattern | Class |
|---|---|
| Returning a List of Text (`gives List of Text`) | `storage-escape` |
| List of Text parameter / call with List of Text argument | `bounded-unsupported` |
| Global List of Text (`hold g as list{...}`) | `bounded-unsupported` |
| Nested List of List of Text; List of Text in Map/Set/other collection | `bounded-unsupported` |
| User list copy/alias (`hold ys as xs`) or reassignment | `storage-escape` |
| Storing iteration-scoped Text view into a List of Text or outer Text binding | `storage-escape` |
| Inserting local `join`/`text_of` Text built in a loop (reused frame buffer) | `storage-escape` |
| Inserting/at/equality/mutation with unknown element provenance | `unknown-storage` |
| Returning an extracted element whose origin union contains local/iteration origins | `text-return-local` |
| Returning an extracted element with unknown origin | `unknown-storage` |
| Load of possibly uninitialized list binding / join mismatch / non-convergence | `text-lifetime-conflict` |
| Non-equality binop on bounded List of Text; `char_code`/`gather`/`read` on lists | `bounded-unsupported` |
| Runtime invalid descriptor/element | `invalid text value` / `invalid UTF-8 text` (bounded runtime) |
| Runtime index out of range / capacity exhausted | `collection index out of range` / `fixed-capacity collection exhausted` |
| Frame overflow / stack limit | `invalid-capacity` / `stack-limit-exceeded` |

## Notes

- Reusing existing classes keeps C/SURU parity and 0.17/0.18 fixture class
  compatibility; `text_list_bad...` fixtures map to the table above.
- `suru_bounded_list_text_*` runtime errors reuse bounded codes (bounds,
  capacity exhausted, invalid capacity/access/element/text/UTF-8); no new
  error codes were introduced.
- Both verifiers reject the same fixtures with the same class; see
  `scripts/check-bounded-memory.sh` section 16 and the final report.
