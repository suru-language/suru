# SURU Language Specification - Version 0.7

**Status:** In development (`0.7.0-dev`). Everything in `spec-0.5.md` and
`spec-0.6.md` remains in force except where this document adds to it.

## 1. Global bindings

Top-level `hold`/`vary` bindings have program scope and one shared storage
location for the whole program.

```suru
vary counter as 0

weave increase
    set counter to counter plus 1
finish weave

invoke increase
invoke increase
show counter        note{ 2 }
```

- Functions read and (for `vary`) update the same global binding.
- A top-level `hold` cannot be assigned in any function.
- A local binding or parameter with the same name shadows the global.
- Top-level statements run in source order. Reading or mutating a global before
  its initializer has executed is a defined runtime error:
  `global '<name>' used before initialization`.
- Reference-valued globals are released at program shutdown or when replaced.

## 2. Text iteration

`repeat each` accepts Text in addition to List, Map, and Set.

```suru
repeat each character in text{Hello}
    show character
finish repeat
```

- The loop variable is one Unicode code point as a single-code-point Text.
- Iteration is in source order and costs O(n) for n code points.
- `skip repeat` and `leave repeat` behave as in other loops.
- The Text is immutable and observed through a retained snapshot.
- Empty Text runs zero times.

## 3. Text length

`invoke length using some_text` returns the number of code points in O(1) time;
the count is computed once when the immutable Text value is created.

## 4. Reserved words

No new reserved words in 0.7. `at` remains both a postfix index operator and a
builtin invocation name.
