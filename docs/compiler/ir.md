# SURU IR (Intermediate Representation) — Version 0.6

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
- `list<T>`, `set<T>`, `map<K,V>` for any value type T/K/V (recursive);
  all reference values map to one opaque runtime pointer in the backend.
  `text` is a reference value in 0.5.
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
map.make     tN, tK0, tV0, ...  ; construct map; dest type map<K,V>
map.get      tN, tMap, tKey     ; checked lookup; tN: value type
map.contains tN, tMap, tKey     ; tN: bool
map.insert   slot, tKey, tVal   ; key must be absent
map.replace  slot, tKey, tVal   ; key must be present
map.remove   slot, tKey         ; key must be present
list.append  slot, tValue
list.replace slot, tIndex, tValue
list.remove  slot, tIndex
set.make     tN, tA, ...        ; dest type set<T>
set.add      slot, tValue
set.discard  slot, tValue
set.contains tN, tSet, tValue   ; tN: bool
set.at       tN, tSet, tIndex   ; tN: element type
map.key_at   tN, tMap, tIndex   ; tN: key type (insertion order)
text.join    tN, tTextA, tTextB ; tN: text
text.of      tN, tValue         ; tN: text (Int|Bool|Text)
collection.detach slot          ; COW: make slot storage unique
collection.release slot         ; release a slot's reference (incl. Text)
```

List instructions carry their declared types in the IR operand metadata
(`a_type`, `b_type`, `dest_type`) so the verifier can reject inconsistent
element types, non-list operands, and non-Int indices.

Loop lowering: condition block → `brc` to body/exit; body ends with `br` back
to the condition block (back-edge); `leave repeat` compiles to `br` exit;
`skip repeat` compiles to the loop's continue target.

Mutation ops name the target variable slot and carry the collection type in
operand metadata. `collection.detach` runs before each mutation;
`collection.release` runs at scope/iteration/return cleanup (see the memory
ADR for the ownership contract).

`repeat each` lowering: preheader stores a retained snapshot of the List/Map/Set
(evaluated once) and captures its length once; the body reads elements via
`list.at`, map keys via `map.key_at`, or set elements via `set.at`;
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
11. Set ops carry a Set target and element-typed operands/results;
    `map.key_at` yields the key type; `text.join` takes/produces Text;
    `text.of` takes Int/Bool/Text and yields Text.
12. `collection.release` accepts any reference type (collections or Text);
    `collection.detach` accepts collections only.

## Optimizer

See `docs/compiler/optimizer.md`.


## 0.18 bounded Text verification and ABI notes

Bounded (`--bounded`) mode now accepts Text function parameters and Text
returns. The bounded verifier runs a module-level summary fixpoint followed by
per-function CFG provenance/lifetime validation in `compiler/src/ir/bounded.c`
(SURU mirror `compiler/selfhost/ownership/borrowing.suru`). IR ops and SIR 1
are unchanged; bounded Text params are `ptr` descriptors passed by value and
Text-returning bounded functions use a hidden trailing caller descriptor
pointer with `void` LLVM return (`suru_bounded_text_copy`). See
`docs/compiler/*-0.18.md` and `docs/safety/*-0.18.md`.
