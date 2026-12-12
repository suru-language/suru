# SURU Language Specification — Version 0.3

**Status:** Frozen for 0.3 implementation. SURU 0.1 and 0.2 remain historical releases.

## 1. Compatibility and identity

SURU 0.3 preserves 0.2 syntax and semantics except for the explicitly revised invocation-argument rules below. Functions use `weave`/`finish weave`; top-level statements are the program body; there is no source-level `main`. `hold`, `vary`, `set`, `invoke`, `give`, `show`, `choose`, `when`, `otherwise`, `finish`, `text{...}`, `note{...}`, word operators, precedence, and optimization levels are unchanged.

No aliases such as `craft`, `fn`, `def`, `for`, or `foreach` are introduced.

## 2. Lists

### 2.1 List literals

```suru
hold scores as list{80, 90, 75, 95}
hold names as list{text{Amina}, text{Brian}}
hold results as list{true, false, true}
```

Grammar:

```
list_literal ::= "list" "{" expression ("," expression)* "}"
```

- Elements are evaluated once, left-to-right.
- All elements must have the same type: `Int`, `Text`, or `Bool`.
- The literal has type `List of Int`, `List of Text`, or `List of Bool`, respectively.
- Mixed element types are compile-time errors.
- Nested lists are deferred and rejected.
- `list{}` is rejected with `cannot infer element type of empty list literal`. There is no untyped empty-list literal in 0.3. An empty list may still be produced by a built-in or function returning `List of T`.

Inside a list element, an unparenthesized invocation may not be followed by a comma; parenthesize it:

```suru
list{(invoke next using 1, 2), 3}
```

Unparenthesized multi-argument calls in this position are rejected. Parentheses are optional for zero- or one-argument calls (an invocation with no following comma is unambiguous).

### 2.2 List types

```
type_name ::= "Int" | "Text" | "Bool" | "List" "of" ("Int" | "Text" | "Bool")
```

`List of T` may appear in parameter and return declarations and is inferred for list-valued variables. `List of List of T` is not supported.

### 2.3 Rebinding and immutability

List values are immutable in 0.3. `hold` prevents rebinding; `vary` permits assigning another list value. Elements cannot be changed in place. `append`, `remove`, and indexed assignment are not part of the language.

### 2.4 Display

`show xs` writes the SURU literal-shaped representation followed by a newline:

```text
list{80, 90, 75, 95}
list{text{Amina}, text{Brian}}
list{true, false}
```

### 2.5 Indexing

```suru
show scores at 0
show scores at (1 plus 1)
```

```
postfix_primary ::= primary ("at" primary)?
```

- The collection must be a list and the index must be `Int`.
- Indexing binds tightly: `scores at 0 plus 1` means `(scores at 0) plus 1`.
- Complex indexes use parentheses: `scores at (i plus 1)`.
- Indices are zero-based and evaluated once.
- The result has the list's element type.
- Negative or out-of-range indices cause a defined runtime error: a diagnostic on stderr with source file/line where available and nonzero process exit. It is never an unchecked memory access.

`at least` and `at most` retain their existing comparison meaning.

Equality (`is`, `differs from`) on `List` values is deferred in 0.3 and rejected at compile time; no structural or reference equality is defined.

### 2.6 Length

```suru
hold n as invoke length using scores
```

`length` is a reserved built-in invoked with ordinary SURU call syntax. It takes exactly one list argument and returns `Int`. It may be used wherever a typed invocation is valid, and may be discarded in a statement call.

## 3. Collection iteration

```suru
hold numbers as list{10, 20, 30}
repeat each number in numbers
    show number
finish repeat
```

```
each_loop ::= "repeat" "each" identifier "in" expression NEWLINE
              statement* "finish" "repeat" NEWLINE
```

1. The collection expression is evaluated once on entry and must be a list.
2. Its length is evaluated once; indices are visited from zero to length minus one.
3. The current element is bound to the iteration variable, which is immutable and visible only in the loop body scope.
4. The body executes once per element; an empty collection executes zero iterations.
5. Nested loops are supported. The variable's type is the list element type.
6. `leave repeat` exits the innermost loop. `skip repeat` advances to the innermost loop's step (increment index), then re-evaluates its condition. Both remain invalid outside loops.
7. A collection loop does not satisfy value-return-path analysis, matching `repeat while`.

Map/range iteration, iterator protocols, labels, parallel/asynchronous loops, and mutation during iteration are deferred.

## 4. Invocation arguments

Calls remain valid in statement and expression positions:

```suru
invoke add using 10, 20
hold total as invoke add using 10, 20
show invoke add using (invoke multiply using 2, 3), 4
```

- Arguments are full expressions separated by commas and ending at the enclosing statement/delimiter boundary.
- Parenthesized expressions delimit nested invocations and their argument commas.
- An unparenthesized nested invocation followed by another comma is rejected with a diagnostic explaining that parentheses are required. This removes 0.2's greedy innermost-comma rule.
- `invoke f using invoke g using 1` is accepted: it has no ambiguous following comma.
- Wrong arity, wrong argument types, malformed separators, and calls to `Nothing` in value positions are compile-time errors.

## 5. Arithmetic and optimization

All 0.2 rules remain normative: add/sub/mul wrap modulo 2^64; division truncates toward zero; remainder takes the dividend sign; division/remainder by zero and Int64-min divided by −1 trap at runtime and are never folded.

`-O0` remains the default and performs no optional passes. `-O1` performs only the conservative documented passes. Every valid program must have equivalent stdout, stderr/defined runtime errors, and exit status at both levels.

## 6. Invalid examples (must be rejected)

```suru
hold xs as list{1, text{a}}      note{ mixed element types }
hold xs as list{}               note{ cannot infer element type }
hold xs as list{list{1}}         note{ nested lists deferred }
show 5 at 0                     note{ indexing requires a list }
hold xs as list{1}
show xs at text{a}              note{ index must be Int }
hold xs as list{1}
hold ys as list{1}
show xs is ys                   note{ equality on lists deferred }
repeat each x in 5              note{ iteration requires a list }
    show x
finish repeat
invoke f using invoke g using 1, 2   note{ parenthesize the nested call }
```

## 7. Deferred

Mutable elements, `append`/`remove`, maps/sets, nested collections, comprehensions, modules/imports, structures/enums/generics, concurrency/async, advanced errors, ownership/borrowing, package infrastructure, debugger, language server, and self-hosting remain deferred.
