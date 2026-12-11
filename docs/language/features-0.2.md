# SURU 0.2 — Supported and Unsupported Features

Status labels: **Implemented** (working code + tests) · **Partial** · **Designed**
(documented, not implemented) · **Deferred** (intentionally postponed) ·
**Blocked**.

## Implemented (0.2 scope, after M2–M5)

| Feature | Syntax | Notes |
|---------|--------|-------|
| Output | `show <expr>` | Int/Text/Bool + newline |
| Immutable decl | `hold name as <expr>` | Reassignment is an error |
| Mutable decl | `vary name as <expr>` | `set` requires this |
| Assignment | `set name to <expr>` | Type must match |
| Function decl | `weave name [taking p as T, ...] [gives T] ... finish weave` | Typed params; immutable params |
| Invocation | `invoke name using [expr (, expr)*]` | Statement and expression positions; forward calls; recursion |
| Returns | `give` / `give <expr>` | Return-path analysis enforced |
| Typed returns | `gives Int/Text/Bool` | Absent ⇒ `Nothing` |
| Conditional | `choose/when/otherwise ... finish choose` | Bool conditions |
| Loop | `repeat while <Bool> ... finish repeat` | Pre-test loop; body scope |
| Loop control | `leave repeat`, `skip repeat` | Innermost loop only |
| Entry point | top-level executable statements | No source-level `main` |
| Globals | top-level `hold`/`vary` | Readable (and settable if `vary`) from functions |
| Parens | `(<expr>)` | Implemented in 0.2 |
| Text/Bool/Int literals | `text{...}`, `true`, `false`, digits | Unchanged from 0.1 |
| Comments | `note{...}` | Balanced braces |
| Operators | word operators, precedence as in 0.1 | Unchanged |
| Optimizer | `-O0` (default), `-O1` (fold, propagate, DCE, const-branch) | Equivalent output guaranteed by tests |
| IR | typed params/returns, calls, loops/back-edges | `docs/compiler/ir.md` |

## Designed (specified, not yet implemented)

- None at 0.2 freeze.

## Deferred (intentionally out of 0.2.0)

- `craft` legacy mode / migration utility for 0.1 sources.
- `repeat each`, range loops, labeled loops, loop `otherwise`.
- Overloading, default/named/variadic arguments.
- Explicit type annotations on variables, generics.
- Modules/imports, user-defined types.
- Packages, debugger, language server.
- Optimizations beyond `-O1` set (loop optimizations, inlining, etc.).
- Self-hosting.

## Type rules (unchanged from 0.1, plus returns)

- Arithmetic/comparison: `Int` only. Equality: same type. Logic: `Bool` only.
- `when`/`repeat while` conditions: `Bool` only.
- Call arguments: exact count, exact types, no implicit conversion.
- `give` value type must equal the declared `gives` type exactly.

## Arithmetic semantics (normative)

`plus`/`minus`/`times` wrap mod 2^64. `divided by`/`remainder of` truncate
toward zero (remainder takes dividend sign) and trap on zero divisor and on
Int64-min ÷ −1. The optimizer never folds the trapping cases.
