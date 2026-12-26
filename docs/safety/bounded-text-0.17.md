# Bounded Text - Version 0.17

Status: implemented slice (compiler-internal prototype). Opt-in via
`--bounded`; legacy default Text (reference-counted/COW managed objects)
is unchanged.

## Representation (D1)

A bounded Text value is an internal descriptor (never exposed as source
syntax, never in SIR 1):

```
struct SuruBoundedText {
    const uint8_t *bytes;   /* explicit byte sequence, not NUL-dependent */
    int64_t byte_len;       /* exact UTF-8 byte length */
    int64_t scalar_len;     /* exact Unicode scalar count */
    int64_t capacity;       /* max writable bytes (kind=2), else 0 */
    int64_t kind;           /* 1=static literal, 2=stack-owned, 3=view */
};
```

Size 40 bytes, alignment 8. All existing Text IR types remain `ptr`
(descriptor pointer). Descriptor invariants (`byte_len <= 1 MiB`,
`scalar_len <= byte_len`, `capacity` rules, valid kind, non-null bytes when
`byte_len > 0`) are enforced by the runtime on every operation
(`SURU_BND_ERR_INVALID_TEXT` on violation). Bytes are immutable through every
Text value/view; `vary` Text only reassigns which descriptor a binding holds.

## Storage classes

| Kind | Storage | Lifetime | Capacity | Cleanup |
|---|---|---|---|---|
| 1 static literal | read-only module constant emitted once per distinct literal | whole program | 0 | deterministic no-op |
| 2 stack-owned | function-entry stack buffer (`join`/`text_of`) | owning function frame | inferred max bytes | deterministic no-op (no refcount) |
| 3 view | descriptor in stack slot pointing into source bytes | parent/source lifetime (`at`, iteration char) | 0 | deterministic no-op |

Static literal bytes are emitted once with exact length (no NUL reliance for
length); repeated references share one descriptor. `const.text` binds a
pointer to the static descriptor; there is no `suru_text_from_cstr` or heap
Text object.

## Supported allocation-free operations

Text literals; local immutable/mutable bindings and literal/join rebinding;
immutable module-level `hold` Text globals initialized from a literal; scalar
`length`; scalar `at`; `repeat each` iteration (including `skip`/`leave`);
`show` (exact bytes + newline, empty prints a newline); equality
(`is`/`differs from`); two-operand `join`; Int/Bool `text_of`; internal
byte-length/char-at-byte/advance helpers.

## Owned/borrowed view summary

- Construction (`join`, `text_of`) produces a stack-owned descriptor (kind 2)
  in a compiler-allocated buffer; failure never publishes a partial value and
  preserves the previous binding.
- `at`/iteration produce non-owning views (kind 3) into their source bytes;
  views have no cleanup and cannot outlive the source storage (see
  `text-lifetime-rules-0.17.md`).
- Static literals and immutable literal globals have program lifetime.

## Explicitly unsupported (rejected before emission)

Text parameters/returns, mutable Text globals, collections of Text
(`List`/`Map`/`Set` of Text, `gather`, `sorted`, `sorted_keys`), unbounded
`read_text`/process/argv Text, dynamic capacity growth, source
capacity/region/borrow syntax, SIR 2. Unknown/incomplete provenance, capacity
or lifetime fails closed. See `text-capacity-inference-0.17.md` and
`text-escape-analysis-0.17.md`.

## Boundaries and limitations

This is a prototype slice, not a formal proof. Safety rests on: strict UTF-8
scanning (`utf8-view-model-0.17.md`), conservative capacity inference with
runtime length checks, provenance/lifetime verification
(`text-lifetime-rules-0.17.md`), and allocation-free runtime helpers
(`../runtime/bounded-text-runtime-0.17.md`). Startup, compiler host, C
platform/bootstrap and LLVM are outside the guarantee. The current verifiers
do not implement a full interprocedural Text borrow model, and the C and SURU
verifiers track provenance at different depths (see
`../compiler/text-provenance-verifier-0.17.md`).
