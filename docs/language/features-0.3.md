# SURU 0.3 — Feature Matrix

Labels: **Implemented** (code + tests), **Partial**, **Designed** (specified only),
**Deferred**, **Blocked**, **Not tested**.

## Implemented

| Feature | Syntax | Notes |
|---------|--------|-------|
| List literal | `list{1, 2, 3}` | Homogeneous Int/Text/Bool |
| List type | `List of Int` / `Text` / `Bool` | Params, returns, inference |
| List display | `show xs` | Prints `list{...}` |
| Indexing | `xs at i` | Zero-based, tight binding, checked at runtime |
| Length | `invoke length using xs` | Int result |
| List iteration | `repeat each x in xs ... finish repeat` | Immutable, loop-scoped variable |
| Nested calls | `invoke f using (invoke g using 1, 2), 3` | Parentheses delimit nested argument commas |
| Rebinding | `hold` / `vary` | Elements immutable |
| Loop control | `leave repeat`, `skip repeat` | Works in both loop forms, innermost |

## Designed (specified, not implemented)

- None beyond the 0.3 scope.

## Deferred

- Mutable list elements, `append`, `remove`, indexed assignment.
- Empty-list literal `list{}` (compile-time rejection documented; empty lists from values are fine).
- Mixed-type lists / common element type.
- Nested collections (`List of List of T`), maps, sets, comprehensions.
- Map/range iteration, iterator protocols, loop labels, parallel/async loops.
- Modules/imports, structures, enums, generics.
- Concurrency, asynchronous programming, advanced error propagation, ownership/borrowing.
- Package manager/registry, full debugger, language server, self-hosting.

## Blocked

- None.

## Not tested

- Iteration over an empty list: the zero-iteration semantics are specified, but
  0.3 has no way to construct an empty list value (empty literals are rejected
  and no built-in produces one), so it cannot be exercised end-to-end.
- Nested lists (rejected by design); no support claimed.
- Any deferred feature above; no support claimed.

## Invocation grammar

| Call form | Status |
|-----------|--------|
| `invoke f using` | Implemented |
| `invoke f using 1` | Implemented |
| `invoke f using 1, 2` | Implemented |
| `invoke f using (invoke g using 1, 2), 3` | Implemented |
| `invoke f using invoke g using 1` | Implemented (no following comma) |
| `invoke f using invoke g using 1, 2` | Rejected: parentheses required |
| Calls as list elements | Parenthesize multi-argument calls |

## Type rules

- Lists are homogeneous: element type Int, Text, or Bool only.
- `at` requires a list and an Int index; result is the element type.
- `length` requires one list argument; result Int.
- Iteration variable type = element type; immutable; body-scoped.
- Existing Int/Text/Bool/equality/logic/return rules are unchanged.

## Runtime errors

- Out-of-range (including negative) list index: defined error on stderr with source location where available, nonzero exit.
- No undefined memory access.
