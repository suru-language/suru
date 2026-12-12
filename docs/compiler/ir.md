# SURU IR (Intermediate Representation) — Version 0.3

SURU lowers its AST into a SURU-owned, text-dumpable IR before LLVM code
generation. The IR is independent of LLVM types and APIs.

## Structure

```
module  ::= "module" NEWLINE function*
function::= "fn" name "(" param* ")" ("->" type)? NEWLINE block*
param   ::= name ":" type
block   ::= label ":" instr*
```

The compiler generates a private native entry function whose body is the
program's top-level statements (IR name: `entry` in dumps; the backend maps
it to the native `main` symbol).

## Types

- `i64` — Int
- `text` — Text (pointer to runtime-managed UTF-8 string)
- `bool` — Bool
- `list<i64>` / `list<text>` / `list<bool>` — List of Int/Text/Bool
  (all map to one opaque runtime pointer in the backend)
- `nothing` — void return (functions without `gives`)

## Instructions

```
const.i64    tN, <value>
const.text   tN, "<content>"
const.bool   tN, true|false
load         tN, var             ; read variable slot
store        var, tN             ; write variable slot
binop        tN, <op>, tA, tB    ; add sub mul div mod lt gt le ge eq ne and or
unop         tN, neg|not, tA
call         tN, fn, tA...       ; zero or more args; tN dest iff return != nothing
show         tN
param        name                ; pseudo-instr documenting typed params (IR 0.2)
br           label               ; unconditional
brc          tC, label_t, label_f; conditional (tC: bool)
ret                              ; bare return (Nothing functions)
ret          tN                  ; return with value (typed functions)
list.make    tN, tA, tB, ...     ; construct homogeneous list; dest type list<T>
list.at      tN, tList, tIndex   ; checked element access; tN: element type
list.len     tN, tList          ; length; tN: i64
```

List instructions carry their declared types in the IR operand metadata
(`a_type`, `b_type`, `dest_type`) so the verifier can reject inconsistent
element types, non-list operands, and non-Int indices.

Loop lowering: condition block → `brc` to body/exit; body ends with `br` back
to the condition block (back-edge); `leave repeat` compiles to `br` exit;
`skip repeat` compiles to the loop's continue target.

`repeat each` lowering: preheader evaluates the list and its length once;
condition tests `index < length`; body loads `list.at list, index`, binds the
immutable iteration variable, runs statements; step increments the index and
branches to the condition; exit continues after the loop.

## Dump example

```
fn add(a: i64, b: i64) -> i64
entry:
  binop t0, add, %a, %b
  ret t0
```

## Verification (pre-optimization and pre-backend)

1. Exactly one terminator (`br`/`brc`/`ret`), last in its block.
2. All branch targets exist.
3. Every function has an `entry` block.
4. Temps used are defined before use (SSA-lite).
5. Operand types match each opcode's requirement.
6. `call` arity and argument types match the callee signature; unknown
   callees rejected.
7. `ret` type matches the function's declared return; `nothing` functions
   only bare `ret`, typed functions only valued `ret` (of matching type).
8. Loop back-edges target condition blocks; no other malformed CFG shapes.
9. `list.make` elements all share the declared element type and the dest is
   the matching list type; `list.at` takes a list operand and an Int index and
   yields that element type; `list.len` takes a list and yields Int.
10. Every temp use is dominated by its definition (no cross-block use of an
    undefined or later-defined temp).

## Optimizer

See `docs/compiler/optimizer.md`.
