# Design Decisions for SURU 0.1

Date: 2026-12-10

## 1. Syntax

- **Statement termination**: Use newline only; no semicolons. (Simplifies parsing, matches English-like style.)
- **Unary minus**: Use the keyword `minus` as a prefix operator. This avoids introducing a symbolic hyphen.
- **Operator precedence**: Adapted from C, with word operators:
  - Level 1 (lowest): `or`
  - Level 2: `and`
  - Level 3: equality (`is`, `differs from`)
  - Level 4: relational (`above`, `below`, `at least`, `at most`)
  - Level 5: additive (`plus`, `minus`)
  - Level 6: multiplicative (`times`, `divided by`, `remainder of`)
  - Level 7: unary (`not`, `minus`)
- **Multi‑word operators**: The lexer emits separate tokens for each word; the parser will combine them when they appear consecutively. This simplifies lexing while keeping the language grammar clear.
- **No parameters or return values in 0.1**: The `give` keyword is reserved; functions are void and take no arguments. Invocation uses `invoke name using`.
- **Conditional syntax**: `choose` with one or more `when` arms and an optional `otherwise`, terminated by `finish choose`.
- **Block scoping**: Each `choose` body and function body creates a new scope; shadowing allowed.
- **Types**: `Int` (64‑bit), `Text` (UTF‑8), `Bool`; static type checking with inference from initialiser.

## 2. Implementation

- **Lexer**: Recognises `note{...}` and `text{...}` as balanced‑brace regions; treats newline as a token.
- **Parser**: Recursive descent with precedence climbing.
- **IR**: A custom text‑based IR will be generated before LLVM codegen.

## 3. Deferred

- Loops (`repeat`) and `give` statements are not implemented in 0.1.
- Function parameters and return values are deferred.
- Typed variables (explicit types) are deferred.
- Modules and imports are deferred.
