# SURU IR (Intermediate Representation)

SURU lowers its AST into a SURU-owned, text-dumpable IR before LLVM code generation. The IR is independent of LLVM types and APIs.

## Structure

A module contains functions; functions contain basic blocks; blocks contain instructions.

```
module        -> (fn <name>)+ with one entry function 'main'
fn            -> blocks; entry block always "entry"
block         -> label: instr*
instr         -> one of the operations below
```

## Types

- `i64` — Int
- `text` — Text (pointer to runtime-managed UTF-8 string)
- `bool` — i1

## Instructions

```
const.i64   <dest>, <value>
const.text  <dest>, "<content>"
const.bool  <dest>, true|false
load        <dest>, <var>            ; read variable value
store       <var>, <src>             ; write variable
binop       <dest>, <op>, <a>, <b>   ; op in {add,sub,mul,div,mod,lt,gt,le,ge,eq,ne,and,or}
unop        <dest>, <op>, <a>        ; op in {neg,not}
call        <fn>                     ; void call
show        <src>                    ; print value + newline
br          <cond>, <label_true>, <label_false>
br          <label>                  ; unconditional
ret                                  ; end of function
```

## Verification

Before codegen, the IR is verified:
1. Every block is terminated by exactly one `br`/`ret`.
2. Every referenced label and function exists.
3. Every use is dominated by its definition (per-function SSA-lite checks).
4. Instruction operand types match (e.g. `add` on i64).

## Example

```suru
craft main
    hold x as 40
    show x plus 2
finish craft
```

IR (illustrative):

```
fn main
entry:
  const.i64 t0, 40
  store x, t0
  load t1, x
  const.i64 t2, 2
  binop t3, add, t1, t2
  show t3
  ret
```
