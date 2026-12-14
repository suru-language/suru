# SURU Language Specification — Version 0.5

**Status:** Frozen for implementation. SURU 0.1–0.4 remain historical releases.
Everything from `spec-0.4.md` remains in force except where this document changes
it.

## 1. Types

```
type ::= Int | Text | Bool
       | List of type
       | Set of type
       | Map of type to type
```

- Collection types nest arbitrarily: `List of Map of Text to Set of Int`.
- `Map of Map of Int to Text to Bool` parses the *inner* map as the key (its
  `to` binds first); map values nest naturally.
- `Nothing` is not a value type and may not appear as an element, key, value,
  parameter, or variable type.
- Types are inferred from literals/initializers and checked structurally.
  Two types are equal when their structure is equal.

## 2. Values and references

`Int` and `Bool` are immediate values. `Text`, `List`, `Map`, and `Set` are
reference values. All reference values are immutable through any binding except
a mutable (`vary`) binding, and mutation uses copy-on-write:

```suru
vary xs as list{1, 2}
vary ys as xs
invoke append using xs, 3
show ys   note{ list{1, 2} }
show xs   note{ list{1, 2, 3} }
```

A stored map key or set element is never mutated in place: mutating an alias
detaches it, so keys and elements keep their hash and value.

## 3. Collections

### 3.1 Constructors and empties

```suru
list{1, 2, 3}                 note{ List of Int }
set{1, 2, 2}                  note{ Set of Int; duplicates collapse }
map{text{a} to 1}             note{ Map of Text to Int }
empty List of Int
empty Set of Text
empty Map of Text to List of Int
```

`list{}`, `set{}`, and `map{}` are rejected; use `empty <type>`. Elements,
keys, and values must share one type; mixed types are compile errors.

### 3.2 Sets

```suru
vary s as empty Set of Int
invoke add using s, 1        note{ duplicate add is a no-op }
invoke discard using s, 1    note{ absent discard is a no-op }
show invoke contains using s, 1
show invoke length using s
```

Only `vary` targets may be mutated. Display is `set{...}` in insertion order.

### 3.3 Maps

```suru
vary m as empty Map of Text to Int
invoke insert using m, text{a}, 1   note{ key must be absent }
invoke replace using m, text{a}, 2  note{ key must be present }
invoke remove using m, text{a}      note{ key must be present }
show invoke contains using m, text{a}
show invoke get using m, text{a}    note{ missing key = runtime error }
show invoke length using m
```

Keys may be any value type (`Int`, `Text`, `Bool`, `List`, `Map`, `Set`);
`Text` keys compare by content. Display is `map{k to v, ...}` in insertion
order. Missing-key/duplicate-key/presence violations are defined runtime
errors with source location.

### 3.4 Lists

Unchanged from 0.4: `list{...}`, `xs at i`, `invoke append/replace/remove`,
`invoke length`, and `at` may return nested collections or Text.

## 4. Iteration

```suru
repeat each x in xs   ... finish repeat   note{ List: elements }
repeat each k in m    ... finish repeat   note{ Map: keys, insertion order }
repeat each e in s    ... finish repeat   note{ Set: elements, insertion order }
```

- The collection expression and its length are captured once (snapshot).
- The iteration variable is immutable, loop-scoped, and has the element/key
  type.
- Mutation of the source binding inside the body detaches it; the loop keeps
  visiting the snapshot.
- `leave repeat` / `skip repeat` apply to the innermost loop.
- Text is not iterable.

## 5. Structural equality

`is` and `differs from` compare any two values of the same type:

- `Int`/`Bool`: value equality.
- `Text`: byte content equality.
- `List`: ordered element-wise equality.
- `Set`: unordered membership equality.
- `Map`: unordered key→value association equality (insertion order ignored).
- Cycles cannot exist (types are finite and non-recursive), so recursion
  terminates.

## 6. Dynamic Text

```suru
show invoke join using text{Hello, }, text{SURU}, text{!}
show invoke text_of using 42
show invoke text_of using true
show invoke length using text{caf\u{e9}}   note{ 4 code points }
```

- `join` concatenates two or more `Text` arguments left to right.
- `text_of` converts `Int`, `Bool`, or `Text` to its display form.
- `length` on Text counts Unicode code points; hashing/equality remain
  byte-exact.
- Text literals are reference values produced at evaluation time; they obey
  the same ownership rules as collections.
- `add`, `discard`, `join`, `text_of` are reserved words in 0.5 (in addition
  to the 0.4 builtins), so they cannot be identifiers or function names.

## 7. Display

`show` prints `text{...}` (escaped), `list{...}`, `set{...}`, and
`map{k to v, ...}`; nested collections render inline.

## 8. Memory

Reference counting with copy-on-write, extended to nested values: containers
retain reference children, release them on destruction, and shallow-copy with
retention on COW. No cycles exist, so no tracing GC is required. Allocation
failure and invalid access/mutation are defined runtime errors with nonzero
exit. Full contract: `docs/decisions/` memory records.

## 9. Deferred

Modules/imports, concurrency/parallelism, text slicing/search/regex, mutable
text, recursive types, cycle collection, and self-hosting.
