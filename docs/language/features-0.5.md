# SURU 0.5 — Feature Matrix

Labels: **Implemented** · **Partial** · **Designed** · **Deferred** · **Blocked** · **Not tested**

## Implemented

| Feature | Syntax | Notes |
|---------|--------|-------|
| Nested types | `List of Map of Text to Set of Int` | Arbitrary depth, finite |
| Nested literals/values | `list{list{1}, map{1 to 2}}` | Homogeneous per level |
| Nested indexing/get | `xs at 0 at 1`, `invoke get using m, k` | Returns nested values |
| Set literal/type/empty | `set{1,2}`, `Set of Int`, `empty Set of Int` | Duplicates collapse |
| Set ops | `add`, `discard`, `contains`, `length` | `vary` targets only |
| Set display | `show s` | `set{...}` insertion order |
| Map keys/elements | any value type | Collections allowed |
| Map iteration | `repeat each k in m` | Keys, insertion order |
| Set iteration | `repeat each e in s` | Elements, insertion order |
| List iteration | `repeat each x in xs` | Elements |
| Structural equality | `a is b` / `a differs from b` | List ordered; Map/Set unordered; Text bytes |
| Dynamic Text | `invoke join`, `invoke text_of` | Immutable refcounted Text |
| Text length | `invoke length using s` | Unicode code points |
| COW for nested values | assignment + mutation | Aliases unchanged |
| Deterministic reclamation | refcount | Scope/loop/return cleanup |

## Deferred

- Modules/imports, concurrency/parallelism.
- Text slicing, search, regex, conversion from arbitrary values, formatting.
- Mutable Text.
- Recursive/nominal types; cycle collection.
- User-defined structures, enums, generics.
- Package tooling, debugger, language server, self-hosting.

## Not tested

- Nothing implemented is knowingly untested; suites are listed in the release
  report. Text with embedded NUL bytes is not constructible (UTF-8 sources).

## Rules summary

- Only `vary` bindings are mutable; `hold`, parameters, temporaries reject.
- Map insert requires absent; replace/remove require present.
- Set add/discard are idempotent.
- `repeat each` snapshots; maps iterate keys; text is not iterable.
- Collection equality: lists ordered, text content, maps/sets unordered.
- Reserved words add `add`, `discard`, `join`, `text_of`.
