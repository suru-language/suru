# SURU 0.4 — Feature Matrix

Labels: **Implemented** (code + tests), **Partial**, **Designed** (specified only),
**Deferred**, **Blocked**, **Not tested**.

## Implemented (0.4 scope)

| Feature | Syntax | Notes |
|---------|--------|-------|
| Typed empty list | `empty List of Int` | Also Text/Bool |
| Typed empty map | `empty Map of Text to Int` | All scalar key/value combinations |
| List append | `invoke append using xs, v` | `vary` target only |
| List replace | `invoke replace using xs, i, v` | Checked index |
| List remove | `invoke remove using xs, i` | Checked index |
| Map literal | `map{text{a} to 1, text{b} to 2}` | Homogeneous key/value types |
| Map type | `Map of Text to Int` | Scalar keys/values |
| Map length | `invoke length using m` | Int |
| Map contains | `invoke contains using m, k` | Bool |
| Map get | `invoke get using m, k` | Missing key = defined runtime error |
| Map insert | `invoke insert using m, k, v` | Key must be absent |
| Map replace | `invoke replace using m, k, v` | Key must be present |
| Map remove | `invoke remove using m, k` | Key must be present |
| Map display | `show m` | Insertion order |
| Value semantics | COW on mutation | Aliases unchanged |
| Deterministic reclamation | Reference counting | Scope/iteration/return cleanup |
| Snapshot iteration | `repeat each` | Mutation during loop is safe |
| Bounds/missing-key errors | Defined runtime errors | stderr + source location + nonzero exit |

## Deferred

- Sets (0.5.0).
- Nested collections: `List of List`, `Map of Text to List`, etc.
- Map and set iteration.
- Tracing GC / cycle collection.
- Ownership/borrowing syntax, regions.
- Modules/imports, generics, user structures, enums.
- Concurrency, async, advanced errors.
- Package manager/registry, debugger, language server, self-hosting.

## Blocked

- None.

## Not tested

- Nothing in the implemented scope is knowingly untested; the final report
  records exact suites and any gaps (e.g. allocation-failure paths only where
  the runtime test hook can exercise them).

## Semantics summary

- Only `vary` bindings may be mutated; `hold`, parameters, temporaries rejected.
- Mutation clones shared storage (COW); aliases keep their value.
- `repeat each` iterates a retained snapshot with length captured once.
- Map keys: Int/Text/Bool; Text compares by content; FNV-1a hashing.
- `insert` requires absent, `replace`/`remove` require present; `get` requires
  present. Mismatches are defined runtime errors.
- Arithmetic/optimizer semantics are unchanged from 0.3.
