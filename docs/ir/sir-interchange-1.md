# SIR 1 — SURU IR Interchange Format

Status: implemented in 0.9.0 (M7). SIR 1 is a **versioned, line-oriented text
format** that carries a whole SURU IR module losslessly enough for the C
verifier, optimizer, and backend to consume it without re-running the C front
end.

- Writer: `compiler/selfhost/sir/writer.suru` (SURU)
- Reader: `compiler/selfhost/sir/reader.suru` (SURU)
- C adapter: `compiler/src/sir/sir.c` + `compiler/include/suru/sir.h`
- CLI: `suru sir-dump <file.sir>`, `suru sir-verify <file.sir>`,
  `suru sir-build <file.sir> [-o out] [-O0|-O1]`

The canonical IR dump (`suru ir`) is **not** SIR. It is a lossy debugging view:
it omits the globals table and most operand types. SIR 1 is a typed superset.

## 1. Encoding rules

- One record per line; fields are separated by single spaces.
- The file is UTF-8. Text payloads are escaped (§3) so a payload never
  contains a raw newline.
- Lines are emitted in a fixed order; the writer never iterates a `Map`.
- A trailing newline terminates the last line. No blank lines anywhere.
- Parsing is strict: unknown version, unknown directive, unknown opcode,
  missing required field, duplicate function/block/temp definition, dangling
  reference, or trailing tokens are all errors. The reader never repairs.

## 2. Grammar

```
sir-file    := header source? globals? function* EOF
header      := "sir 1"
source      := "source " path
globals     := "globals" global* "end"
global      := "  " slot " " type " " mutability
mutability  := "mutable" | "immutable"
function    := "fn " name "(" params? ")" ret? block+ "end"
params      := param (", " param)*
param       := name ": " type
ret         := " -> " type            ; omitted when the return is Nothing
block       := "  " label ":" instr*
instr       := "    " instruction
```

Notes:

- `path` is the source path used for runtime diagnostics. It is optional and
  may be empty.
- `Nothing` is never written as a return type; the absence of `->` means
  `Nothing`.
- Blocks appear in the order the dump prints them (declaration order, then the
  synthetic entry function last).
- Types are the canonical SURU type spellings: `Int`, `Text`, `Bool`,
  `Nothing`, `List of T`, `Set of T`, `Map of K to V`.

## 3. Escaping

Text literals (only `const.text` payloads) use the same escapes as the AST
dump:

| Raw | Escaped |
|---|---|
| `\` | `\\` |
| `"` | `\"` |
| newline | `\n` |
| tab | `\t` |
| carriage return | `\r` |

`const.text` is written as `"..."`; all other text fields are bare tokens that
never contain spaces (temp names, slots, labels, function names, types, opcode
names).

## 4. Instruction forms

Each instruction begins with a 4-space indent. `T` is a temp `%tN`; `S` is a
slot; `L` is a block label; `ty` is a type; `n` is a decimal integer.

| Form | Opcode |
|---|---|
| `T : ty = const.i64 n` | `IR_CONST_I64` |
| `T : ty = const.bool true\|false` | `IR_CONST_BOOL` |
| `T : ty = const.text "..."` | `IR_CONST_TEXT` |
| `T : ty = load S` | `IR_LOAD` |
| `store S, T : ty` | `IR_STORE` |
| `T : ty = binop <op> Ta : aty, Tb : bty` | `IR_BINOP` |
| `T : ty = unop <op> Ta : aty` | `IR_UNOP` |
| `T : ty = call name(Ta, Tb, ...)` / `call name(...)` | `IR_CALL` |
| `show T : ty` | `IR_SHOW` |
| `T : ty = list.make ty(Ta, Tb, ...)` | `IR_LIST_MAKE` |
| `T : ty = set.make ty(...)` | `IR_SET_MAKE` |
| `T : ty = map.make ty(Tk to Tv, ...)` | `IR_MAP_MAKE` |
| `T : ty = list.at Ta : aty, Tb : bty` | `IR_LIST_AT` |
| `T : ty = collection.len Ta : aty` | `IR_LIST_LEN` |
| `T : ty = map.get Ta : aty, Tb : bty` | `IR_MAP_GET` |
| `T : ty = map.contains Ta : aty, Tb : bty` | `IR_MAP_CONTAINS` |
| `list.append S, Ta : aty` | `IR_LIST_APPEND` |
| `list.replace S, Ta : aty, Tb : bty` | `IR_LIST_REPLACE` |
| `list.remove S, Ta : aty` | `IR_LIST_REMOVE` |
| `map.insert S, Ta : aty, Tb : bty` | `IR_MAP_INSERT` |
| `map.replace S, Ta : aty, Tb : bty` | `IR_MAP_REPLACE` |
| `map.remove S, Ta : aty` | `IR_MAP_REMOVE` |
| `set.add S, Ta : aty` | `IR_SET_ADD` |
| `set.discard S, Ta : aty` | `IR_SET_DISCARD` |
| `T : ty = set.contains Ta : aty, Tb : bty` | `IR_SET_CONTAINS` |
| `T : ty = set.at Ta : aty, Tb : bty` | `IR_SET_AT` |
| `T : ty = set.union Ta : aty, Tb : bty` | `IR_SET_UNION` |
| `T : ty = set.intersection ...` | `IR_SET_INTERSECTION` |
| `T : ty = set.difference ...` | `IR_SET_DIFFERENCE` |
| `T : ty = text.at Ta : aty, Tb : bty` | `IR_TEXT_AT` |
| `T : ty = text.gather Ta : aty` | `IR_TEXT_GATHER` |
| `T : ty = text.read Ta : aty` | `IR_TEXT_READ` |
| `T : ty = set.sorted Ta : aty` | `IR_SET_SORTED` |
| `T : ty = map.sorted_keys Ta : aty` | `IR_MAP_SORTED_KEYS` |
| `T : ty = map.key_at Ta : aty, Tb : bty` | `IR_MAP_KEY_AT` |
| `T : ty = text.join Ta : aty, Tb : bty` | `IR_TEXT_JOIN` |
| `T : ty = text.of Ta : aty` | `IR_TEXT_OF` |
| `T : ty = text.byte_len Ta : aty` | `IR_TEXT_BYTE_LEN` |
| `T : ty = text.char_at_byte Ta : aty, Tb : bty` | `IR_TEXT_CHAR_AT_BYTE` |
| `T : ty = text.advance Ta : aty, Tb : bty` | `IR_TEXT_ADVANCE` |
| `T : ty = args.count` | `IR_ARGS_COUNT` |
| `T : ty = args.arg Ta : aty` | `IR_ARG` |
| `fail_with Ta : aty, Tb : bty` | `IR_FAIL_WITH` |
| `T : ty = file.exists Ta : aty` | `IR_FILE_EXISTS` |
| `T : ty = global.load S (ty)` | `IR_GLOBAL_LOAD` |
| `global.init S, Ta : aty` | `IR_GLOBAL_INIT` |
| `global.store S, Ta : aty` | `IR_GLOBAL_STORE` |
| `collection.detach S (ty)` | `IR_COLLECTION_DETACH` |
| `collection.release S (ty)` | `IR_COLLECTION_RELEASE` |
| `br L` | `IR_BR` |
| `br Ta : ty, L1, L2` | `IR_BR_COND` |
| `ret Ta : ty` / `ret` | `IR_RET` |
| `unreachable` | `IR_UNREACHABLE` |

Type suffixes are written even when a type is absent in the C struct
(`TYPE_NONE`), as the literal token `none`. This keeps the grammar regular and
makes `none` explicit rather than implied by position.

The `dest`/`a`/`b`/`target`/`target2` fields map directly: `T` is `dest`,
`S` is `target`, `L1` is `target`, `L2` is `target2`, `Ta` is `a_temp`, `Tb` is
`b_temp`.

## 5. Losslessness

SIR 1 represents every field the verifier, optimizer, and backend read:

`op`, `dest`, `dest_type`, `a_temp`, `a_type`, `b_temp`, `b_type`, `target`,
`target2`, `arg_temps` (via the parenthesised list), `binop`, `unop`, and the
immediates `a_int`/`a_bool`/`a_text`.

Two fields are deliberately **not** carried:

- `a_var` — only ever written by the C builder and never read by any consumer.
- `line` — source line numbers. SIR 1 is a post-front-end format; runtime
  diagnostics emitted from SIR-built programs report line `0`. This is
  documented and tested (see `docs/compiler/selfhost-pipeline-0.9.md`).

Consequently `suru sir-dump` reproduces `suru ir` **byte-for-byte** for the
corpus: the dump prints neither `a_var` nor `line`.

## 6. Validation

- `scripts/check-selfhost-sir.sh` (CTest `selfhost_sir`): every corpus program
  lowered by the SURU pipeline, written to SIR, read back by the SURU reader,
  re-rendered, and compared to the canonical IR; and `suru sir-dump` on the
  same SIR compared to `suru ir`.
- `tests/selfhost/sir_invalid/`: malformed SIR fixtures that the C reader and
  the SURU reader must both reject, with a canonical class per fixture.
