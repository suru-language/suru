# Text Escape Analysis - Version 0.17

Status: implemented slice (prototype). Enumerates the bounded Text escape
rejections and how the C and SURU verifiers agree on their classes.

## Rejection classes

| Source pattern | Class | Where enforced |
|---|---|---|
| `weave f gives Text` returning a literal / local / view | `storage-escape` | both verifiers (`ret`, reference return) |
| `weave f taking t as Text` or a call with a Text/reference param/arg | `bounded-unsupported` | both verifiers (param + call checks) |
| `vary t as text{...}` at top level (mutable Text global) | `bounded-unsupported` | both verifiers (global init/type checks) |
| empty `List of Text` / Text in collection element position | `bounded-unsupported` | both verifiers (`list.make` type check) |
| storing a Text into a non-compiler-local slot | `storage-escape` | both verifiers (`store` slot-name check) |
| retaining an iteration view (`iter`) into an outer binding | `storage-escape` | both verifiers (kind rule) |
| Text operand with unknown provenance | `unknown-storage` | both verifiers (kind lookups) |
| self-referential `set t to join(t, ...)` growth | `text-capacity-unknown` | both verifiers (capacity cycle guard) |
| join/Text capacity overflow | `text-capacity-overflow` | both verifiers |
| Text op outside the supported subset (e.g. unsupported binop) | `bounded-unsupported` | both verifiers |
| bounded SIR input (`sir` with `--bounded`) | CLI usage error (exit 2) | driver/C CLI (bounded mode requires `.suru`) |

## Function-boundary rules

- Functions may only use and return scalar types in the bounded slice.
- Any reference/Text parameter on a function is rejected for the whole
  program; calls to reference-returning functions or with reference
  arguments are rejected.
- Returning a reference/stack/Text value is rejected; `give invoke at using
  text{abc}, 0` is rejected even though `at` yields a view, because any
  reference return is forbidden.

## Temporary and iteration views

- `text.at` produces a `view`; assigning it to a local Text binding is
  allowed while the source binding/slot is known bounded; returning it is
  rejected.
- The iteration loop variable holds an `iter` view; storing it into a slot
  that already holds a different known kind is rejected as
  `storage-escape` (fixture `tests/bounded/programs/text_iter_escape.suru`).
- Static/stack/view/iter cleanup is a deterministic no-op, so there is no
  refcount/ownership transfer to escape.

## Parity evidence

`scripts/check-bounded-memory.sh` section 14 runs each rejection fixture
through the C compiler (`build --bounded`) and the SURU driver
(`--emit=llvm --bounded --diagnostics=structured`) and asserts the C error
class substring and `verify_failure class=<cls>` agree:
`unsupported_text` (collection of Text, `bounded-unsupported`),
`text_param` (`bounded-unsupported`), `text_return`/`text_view_escape`/
`text_iter_escape` (`storage-escape`), `text_join_growth`
(`text-capacity-unknown`). `global_ref_unsupported` (mutable Text global,
`bounded-unsupported`) is checked by `check_reject_parity` as well.

## Limits

Provenance kinds are tracked in one ordered pass per function (mirroring C);
there is no interprocedural borrow inference and no source-level borrow
annotations. Non-UTF-8 literal bytes are rejected by the C bounded verifier
(`invalid-utf8-literal`) but the SURU lexer rejects non-UTF-8 source files
earlier, so that one case is C-only. Other unsupported bounded operations
(Text `char_code`, `gather`/`sorted` over Text, `read_text`) are rejected as
`bounded-unsupported`/unsupported ops when they reach the bounded verifier.
