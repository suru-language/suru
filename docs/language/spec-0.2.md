# SURU Language Specification — Version 0.2

**Status:** Frozen for implementation (M1). Supersedes `spec-0.1.md` for new
development; `v0.1.0` remains a historical release.

## 1. Design revision from 0.1

1. Functions are declared with `weave` (replaces `craft`). `craft` is **not**
   a keyword in 0.2 and its use is a syntax error with a `weave` hint.
2. The program entry point is the **top-level executable statements**, executed
   in source order. There is no source-level `main`; `main` is an ordinary
   identifier. The compiler generates a private native entry symbol
   internally (an implementation detail never visible in SURU source).
3. Everything else from 0.1 is unchanged: word operators and their precedence,
   `text{...}` literals and escaping, `note{...}` comments, `hold`/`vary`/`set`,
   `choose`/`when`/`otherwise`, `show`, newline-terminated statements,
   `finish <keyword>` block endings.

## 2. Lexical elements

Identifiers, integer literals, `text{...}` (balanced braces; `\{`, `\}`,
`\\` escapes; may span lines), `true`/`false`, and comments `note{...}` are
exactly as in 0.1. Newlines terminate statements. New in 0.2:

### 2.1 Keywords

```
hold vary set weave invoke give show repeat leave skip
choose when otherwise finish using to as taking gives nothing
plus minus times divided by remainder of above below at least at most
is differs from and or not true false
```

### 2.2 Type names

`Int`, `Text`, `Bool`, and `Nothing` are reserved type names (capitalized)
and may not be used as identifiers. `Nothing` is usable only in a `gives`
clause.

### 2.3 Parentheses

`(` and `)` group expressions: `primary ::= ... | "(" expression ")"`.

## 3. Program structure

```
program    ::= ( function_decl | top_statement )*
function_decl ::= "weave" identifier param_clause? return_clause? NEWLINE
                   statement* "finish" "weave"
param_clause  ::= "taking" param ( "," param )*
param         ::= identifier "as" type_name
return_clause ::= "gives" type_name
type_name     ::= "Int" | "Text" | "Bool"
```

- Function signatures are collected before any body is validated, so calls
  may reference functions declared later (forward calls) and functions may
  recurse (directly or mutually).
- Parameters are immutable bindings (like `hold`) visible for the whole
  function body. Parameter names must be unique within a function.
- Functions without `taking` take zero parameters. Functions without `gives`
  return `Nothing`.
- Top-level statements may appear before, between, and after `weave`
  declarations; they execute in source order when the program runs.

### 3.1 Top-level variables (module globals)

A top-level `hold`/`vary` declares a module-level variable. Every function
can read it, and can `set` it only if it was declared with `vary`. `hold`
globals are immutable everywhere. Shadowing a global by a local declaration
is allowed.

## 4. Statements

```
statement   ::= declaration | assignment | show | give | call | conditional
              | loop | leave | skip | NEWLINE
declaration ::= ("hold" | "vary") identifier "as" expression NEWLINE
assignment  ::= "set" identifier "to" expression NEWLINE
show        ::= "show" expression NEWLINE
give        ::= "give" expression? NEWLINE
call        ::= "invoke" identifier "using" argument_list? NEWLINE
argument_list ::= expression ( "," expression )*
conditional ::= ... (unchanged from 0.1)
loop        ::= "repeat" "while" expression NEWLINE statement* "finish" "repeat" NEWLINE
leave       ::= "leave" "repeat" NEWLINE
skip        ::= "skip" "repeat" NEWLINE
```

## 5. Expressions

Precedence (low → high) is unchanged from 0.1: `or` < `and` < equality <
relational < additive < multiplicative < unary < primary. All binary
operators are left-associative except the non-associative equality and
relational levels. Unary `not`/`minus` are right-associative.

One new primary:

```
primary ::= integer | text | "true" | "false" | identifier
          | "(" expression ")"
          | invocation
invocation ::= "invoke" identifier "using" argument_list?
```

### 5.1 Invocation argument rules (frozen)

- Arguments are **full expressions**, separated by commas, and the list ends
  at the statement's newline (or at the end of the enclosing context).
- A nested `invocation` inside an argument list is itself a full expression
  and **greedily consumes all following commas** (innermost-wins):
  `invoke f using invoke g using 1, 2` evaluates `g(1, 2)` and passes its
  single result to `f`. This makes outer argument lists that continue after
  a nested call unrepresentable in 0.2; use an intermediate `hold` or
  parentheses where grouping matters.
- Parenthesized expressions delimit sub-expressions explicitly:
  `invoke f using (1), (2 plus 3)` passes two arguments.

### 5.2 Call typing

- The caller must pass exactly the declared number of arguments, with types
  exactly matching the parameter types (no implicit conversion).
- An invocation used as a value has the callee's return type. Invoking a
  `Nothing` function inside an expression is a type error.
- A bare `invoke` statement may call any function; a returned value is
  discarded.

## 6. Return rules

- A `gives T` function must execute `give expression` (of exactly type `T`)
  on **every reachable path**.
- `choose` satisfies this only if **every** `when` arm and the `otherwise`
  arm each end with a `give`. A `choose` without `otherwise` never satisfies
  the requirement.
- A loop body **never** satisfies the requirement (a loop may execute zero
  times); an explicit `give` after the loop is required.
- A `Nothing` function may use bare `give` to return early, and may fall
  through the end.
- A value-returning function falling through its end is a compile-time
  error.
- `give` with a value in a `Nothing` function, or bare `give` in a
  value-returning function, are compile-time errors.
- `give` at top level is invalid.
- `leave repeat` / `skip repeat` outside a loop are compile-time errors.

## 7. Loops

```
repeat while <Bool-expression>
    <statements>
finish repeat
```

1. The condition is evaluated before each iteration; it must have type
   `Bool`.
2. When true, the body runs; then the condition is re-evaluated.
3. The loop exits when the condition is false. The body may run zero times.
4. The body is a new lexical scope.
5. `leave repeat` exits the innermost active loop; `skip repeat` jumps to
   the condition re-evaluation of the innermost active loop. Both are
   invalid outside a loop.
6. Loop bodies do not affect return-path analysis (see §6).

## 8. Arithmetic semantics (normative for optimizer folding)

Unchanged from the 0.1 implementation and now stated explicitly:

- `plus`, `minus`, `times` wrap modulo 2^64 (two's complement, signed
  interpretation for display). Overflow is defined behavior.
- `divided by` and `remainder of` with a zero divisor are **runtime errors**
  (hardware trap). The optimizer must never fold them.
- `divided by` with dividend `Int`-minimum and divisor `-1` overflows; the
  optimizer must never fold it (it traps at runtime).
- Division truncates toward zero; `remainder of` takes the sign of the
  dividend (C semantics, matching the backend).

## 9. Types

`Int` (64-bit signed), `Text` (immutable UTF-8), `Bool`, `Nothing`
(function returns only). Type rules for operators are unchanged from 0.1.

## 10. Scoping

Program top level is the global scope. Each function body, `choose` arm,
and loop body creates a nested scope. Declarations are visible from their
point of declaration to the end of the enclosing scope; shadowing is
allowed; redeclaration in the same scope is an error. Parameters belong to
the function-body scope.

## 11. Unresolved decisions

None at freeze time. All previously open choices are recorded in
`docs/decisions/`.
