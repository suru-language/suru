# SURU Language Specification — Version 0.4

**Status:** Frozen for implementation. SURU 0.1–0.3 remain historical releases.
Baseline syntax and semantics from `spec-0.3.md` remain in force except where
this document changes them.

## 1. Collection types

```
type_name ::= "Int" | "Text" | "Bool"
            | "List" "of" type_scalar
            | "Map" "of" type_scalar "to" type_scalar
type_scalar ::= "Int" | "Text" | "Bool"
```

`List of T` and `Map of K to V` are supported for scalar `T`, `K`, `V` only.
Nested collections (`List of List of T`, `Map of Text to List of Int`, ...)
are rejected as deferred.

## 2. Typed empty collections

```suru
vary scores as empty List of Int
vary ages as empty Map of Text to Int
empty List of Text
empty List of Bool
```

- `empty <type>` constructs an empty collection of the named collection type.
- The element/key/value type is known statically.
- `list{}` and `map{}` remain invalid; diagnostics suggest `empty List of T`
  or `empty Map of K to V`.
- Empty collections preserve their type through assignment, parameters, and
  return values.

## 3. Collection literals

- Lists: `list{e1, e2, ...}` (unchanged) are homogeneous Int/Text/Bool lists.
- Maps: `map{k1 to v1, k2 to v2, ...}` where every key has one type and every
  value has one type.
- Empty literals are rejected (see above).
- Duplicate map keys are a defined runtime error during construction.
- Display uses SURU literal shape: `list{...}` and
  `map{key to value, ...}` in insertion order; text is printed as
  `text{...}` with `\`, `{`, `}` escaped. Empty values print `list{}`/`map{}`.

## 4. Collection access and length

- `xs at i` retrieves list element `i` (zero-based, `Int` index, checked).
  Tight postfix binding is unchanged.
- `invoke length using xs` returns `Int` for a list or map.
- `invoke contains using m, k` returns `Bool` for a map.
- `invoke get using m, k` returns the map's value type. A missing key is a
  defined runtime error (source location when available, nonzero exit);
  callers check `contains` first for safe retrieval.

## 5. Mutation

Collection mutation uses ordinary SURU invocations:

```suru
invoke append using scores, 88
invoke replace using scores, 0, 100
invoke remove using scores, 0

invoke insert using ages, text{Amina}, 24
invoke replace using ages, text{Amina}, 25
invoke remove using ages, text{Amina}
```

- `append` (List): add one element at the end.
- `replace` (List): `list, index, value`; index must be valid.
- `remove` (List): `list, index`; index must be valid.
- `insert` (Map): key must be absent.
- `replace` (Map): key must be present.
- `remove` (Map): key must be present.
- `replace`/`remove` are resolved by the first argument's type.
- The first argument must be a mutable `vary` variable. `hold` bindings,
  parameters, and temporaries are rejected.

All violations (wrong arity, wrong types, wrong binding mutability, invalid
index, duplicate/absent key) are compile-time errors where statically
knowable and defined runtime errors otherwise.

## 6. Value semantics and aliasing

Assignment aliases storage, but mutation uses copy-on-write:

```suru
vary xs as list{1, 2}
vary ys as xs
invoke append using xs, 99
show ys  note{ prints list{1, 2} }
```

Mutation through one binding is never visible through another. Function
parameters behave the same: mutating a parameter detaches its local binding
and does not change the caller's collection.

## 7. Iteration

`repeat each x in xs ... finish repeat` is unchanged and remains List-only.

- The loop retains a snapshot of the collection and captures its length on
  entry.
- Mutation of the loop's source binding during the body detaches that binding
  but does not affect the snapshot.
- Appended elements are not visited; removals cannot invalidate the loop.
- `leave repeat` exits the innermost loop; `skip repeat` advances the
  innermost loop's step then re-tests its condition.
- Maps are not iterable in 0.4.

## 8. Map keys

- Key types: `Int`, `Text`, `Bool`.
- Keys are immutable values. Text keys compare by content, not pointer.
- Equality: exact type and value. Hash: FNV-1a 64 for text bytes, 64-bit value
  for Int, 0/1 for Bool.
- Insertion order is preserved for display. Iteration order is not yet a
  language feature.

## 9. Memory semantics (normative summary)

Reference counting with copy-on-write. Collections are reclaimed
deterministically when unreachable. Allocation failure is a defined runtime
error. Full contract: `docs/decisions/2026-12-12_memory-management.md`.

## 10. Unchanged

Word operators and precedence, `weave`, top-level entry statements, `hold`/
`vary`/`set`, `choose`, `give` and return-path rules, `text{...}`, `note{...}`,
newline-terminated statements, named `finish` endings, CLI commands, `-O0`
default and `-O1` conservative passes, and all 0.1–0.3 baselines.

## 11. Deferred

Sets, nested collections, map iteration, tracing GC/cycle collection,
ownership/borrowing syntax, modules, generics, user-defined structures,
concurrency, async, advanced errors, package tooling, debugger, LSP, and
self-hosting.
