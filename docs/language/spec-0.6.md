# SURU Language Specification — Version 0.6

**Status:** In development (`0.6.0-dev`). Everything in `spec-0.5.md` remains in
force except where this document adds to it.

## 1. Set algebra

```suru
show invoke union using a, b
show invoke intersection using a, b
show invoke difference using a, b
```

- Each operation takes exactly two `Set` operands of the same element type and
  returns a new set; operands are unchanged.
- Union: elements of the first set in order, then elements of the second set
  that are not already present.
- Intersection: elements of the first set that are also in the second, in the
  first set's order.
- Difference: elements of the first set that are absent from the second, in the
  first set's order.
- Result order is deterministic and never exposes hash-bucket order.

## 2. Text access and construction

```suru
show invoke at using text{café}, 1        note{ a }
vary parts as empty List of Text
invoke append using parts, text{ab}
invoke append using parts, invoke text_of using 7
show invoke gather using parts            note{ ab7 }
show invoke read_text using text{path/to/file.suru}
```

- `at` takes `Text` and an `Int` code-point index and returns one code-point
  `Text`. Negative or out-of-range indices are defined runtime errors.
- `gather` takes `List of Text` and returns a new immutable `Text` assembled
  with one size computation and one allocation. The source list is unchanged.
- `read_text` takes a `Text` path and returns the file contents as `Text`.
  Missing files and invalid UTF-8 are defined runtime errors.
- A `List of Text` plus `append`/`gather` is the incremental text builder; there
  is no mutable string type.

## 3. Sorted views

```suru
hold s as set{3, 1, 2}
show invoke sorted using s            note{ list{1, 2, 3} }

hold m as map{text{b} to 2, text{a} to 1}
show invoke sorted_keys using m       note{ list{text{a}, text{b}} }
```

- `sorted` takes a `Set` of `Int`, `Bool`, or `Text` and returns a new `List`
  of the elements in ascending order.
- `sorted_keys` takes a `Map` with `Int`, `Bool`, or `Text` keys and returns a
  new `List` of the keys in ascending order.
- Ordering: `Int` numeric; `Bool` `false` before `true`; `Text` by UTF-8 code
  point (byte lexicographic for valid UTF-8).
- Nested collection elements/keys are rejected with a compile-time error.
- The source collection is not mutated; insertion order remains the default for
  display and ordinary iteration.

## 4. Reserved words added in 0.6

`union`, `intersection`, `difference`, `gather`, `read_text`, `sorted`,
`sorted_keys`, and the builtin name `at` in invocation position. `at` remains a
postfix list index operator as well; the form is disambiguated by `invoke`.

## 5. Optimizer

`-O1` may fold `length` of statically known literal collections and Text
literals, and may replace set algebra whose operands are constant set literals
with an equivalent constant set construction. Observable output, defined runtime
errors, and exit status are preserved. `-O0` remains the default.

## 6. Deferred

Modules/import statements, sorting map values, set algebra with mismatched
types, sorted views of nested values, concurrency, user-defined types, and a
complete self-hosted parser.
