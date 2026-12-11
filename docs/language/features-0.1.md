# SURU 0.1 — Supported and Unsupported Features

Version 0.1 is intentionally small. This document is the authoritative summary
of what the compiler accepts and what it rejects.

## Implemented

| Feature | Syntax | Notes |
|---------|--------|-------|
| Output | `show <expr>` | Prints value + newline (Int, Text, Bool) |
| Immutable decl | `hold name as <expr>` | Reassignment is a compile error |
| Mutable decl | `vary name as <expr>` | Assignable with `set` |
| Assignment | `set name to <expr>` | Only for `vary`; type must match |
| Functions | `craft name ... finish craft` | No parameters |
| Invocation | `invoke name using` | Must reference an existing function |
| Conditional | `choose` / `when <bool>` / `otherwise` / `finish choose` | Multi-arm |
| Entry point | `craft main ... finish craft` | Exactly one required |
| Integers | `42` | 64-bit signed |
| Text | `text{...}` | Balanced braces; `\{ \} \\` escapes; multiline |
| Booleans | `true` / `false` | |
| Comments | `note{...}` | Balanced braces; not nested |
| Arithmetic | `plus`, `minus`, `times`, `divided by`, `remainder of` | Int only |
| Comparison | `above`, `below`, `at least`, `at most` | Int only → Bool |
| Equality | `is`, `differs from` | Same-type → Bool |
| Logic | `and`, `or`, `not` | Bool only |
| Unary | `minus`, `not` | |

## Operator precedence (low → high)

`or` < `and` < equality (`is`, `differs from`) < relational (`above`, `below`,
`at least`, `at most`) < additive (`plus`, `minus`) < multiplicative (`times`,
`divided by`, `remainder of`) < unary (`not`, `minus`) < primary.

## Not implemented in 0.1 (Deferred)

- Function parameters and arguments; return values (`give` is reserved).
- Loops (`repeat` is reserved).
- Explicit type annotations; generics.
- Modules / imports / packages.
- Closures, first-class functions.
- Exceptions, concurrency, metaprogramming, user-defined operators.
- Standard library beyond `show`.
- Debugger, language server.
- Self-hosted compiler (the bootstrap is in C).

## Type rules

- `Int`: 64-bit signed integers.
- `Text`: immutable UTF-8 strings.
- `Bool`: `true` / `false`.
- Arithmetic requires `Int` operands and yields `Int`.
- Relational comparisons require `Int` operands and yield `Bool`.
- Equality requires operands of the same type and yields `Bool`.
- Logical operators require `Bool` operands and yield `Bool`.
- `when` conditions must be `Bool`.
- Variable types are inferred from the initializer and fixed thereafter.
