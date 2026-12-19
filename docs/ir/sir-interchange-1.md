# SIR 1 — SURU IR Interchange Format

Status: implemented in 0.9.0 (M7/M8). SIR 1 is a **versioned, line-oriented
text format** that carries a whole SURU IR module losslessly enough for the C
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
- The file is UTF-8. Every payload is escaped (§3) so a payload never
  contains a raw space, tab, newline, or backslash.
- Lines are emitted in a fixed order; the writer never iterates a `Map`.
- A trailing newline terminates the last line. No blank lines anywhere.
- Parsing is strict: unknown version, unknown directive, unknown opcode,
  unknown field, bad type/temp, duplicate function/block/temp definition,
  dangling reference, or orphan instruction are all errors. The reader never
  repairs.

The reader rejects only *syntactic* malformation. Semantic mistakes that need
cross-references (use of an undefined temporary, a branch to a missing label,
a call to an unknown function) are left to `ir_verify` so the verifier's own
error classes stay reachable through `suru sir-dump` / `suru sir-build`.

## 2. Grammar

```
sir-file    := "sir 1" source? global* function* EOF
source      := "source " path
global      := "global " slot " " name " " type " " mutability
mutability  := "mutable" | "immutable"
function    := "fn " name " " ret-type param* block* "end"
param       := "param " name " " type
block       := "block " label
instr       := "i " field+
field       := key "=" value
```

Every instruction record is one `i` line whose `key=value` fields carry the
operands. Fields are emitted in this fixed order, and a field is omitted when
its value is empty: `op`, `dest`, `dest_type`, `name`, `a`, `a_type`, `b`,
`b_type`, `args`, `imm`, `label`, `l1`, `l2`, `slot`, `ty`.

Notes:

- `path` is the source path used for runtime diagnostics. It is optional and
  may be empty.
- Functions appear in dump order: declared functions first, then the synthetic
  entry function (`_suru_entry`) last, so `suru sir-dump` reproduces
  `suru ir` byte-for-byte.
- Types are the canonical SURU type spellings: `Int`, `Text`, `Bool`,
  `Nothing`, `List of T`, `Set of T`, `Map of K to V`. The empty value and
  `none` mean "unset". Spaces inside a type are escaped (`Map\sof\sText`).
- Global slots are written as `name$idx`; the C reader maps the slot back to
  the global by index.

## 3. Escaping

All payload values use the same escapes (backslash, newline, tab, space):

| Raw | Escaped |
|---|---|
| `\` | `\\` |
| newline | `\n` |
| tab | `\t` |
| space | `\s` |

Text payloads — `source`, `imm` on `const.text`, and propagated inline
immediates — keep their escapes so a payload never breaks the line or the
single-space field separation. Everything else (temp names, slots, labels,
function names, opcode names) is composed of characters that need no escaping.

## 4. Instruction fields

`T` is a temp `%tN` (negative numbers are legal: `%t-1` marks a value
propagated from a constant); `S` is a slot; `L` is a block label; `ty` is an
escaped type; `n` is a decimal integer. `args` is a comma+space separated
list of temps; `map.make` entries are `K to V` pairs inside that list.

| Opcode | Fields | Meaning |
|---|---|---|
| `const.i64` | `dest`, `dest_type`, `imm=n` | constant integer |
| `const.bool` | `dest`, `dest_type`, `imm=true\|false` | constant boolean |
| `const.text` | `dest`, `dest_type`, `imm=...` | constant text |
| `load` | `dest`, `dest_type`, `slot=S` | load slot into dest |
| `store` | `a`, `a_type`, `slot=S` | store a into slot |
| `binop` | `dest`, `dest_type`, `name=op`, `a`, `a_type`, `b`, `b_type` | binary op |
| `unop` | `dest`, `dest_type`, `name=op`, `a`, `a_type` | unary op |
| `call` | `dest`, `dest_type`, `name=fn`, `a_type`, `args=...` | call fn |
| `show` | `a`, `a_type` | print a |
| `list.make` / `set.make` | `dest`, `dest_type`, `a_type`, `args=...` | build collection |
| `map.make` | `dest`, `dest_type`, `a_type`, `b_type`, `args=K to V, ...` | build map |
| `list.at`, `map.get`, `map.contains`, `set.contains`, `set.at`, `set.union`, `set.intersection`, `set.difference`, `text.at`, `text.join`, `text.char_at_byte`, `text.advance` | `dest`, `dest_type`, `a`, `a_type`, `b`, `b_type` | binary collection/text ops |
| `collection.len`, `map.sorted_keys`, `text.gather`, `text.read`, `text.of`, `text.byte_len`, `set.sorted`, `file.exists` | `dest`, `dest_type`, `a`, `a_type` | unary collection/text ops |
| `list.append`, `set.add`, `set.discard`, `args.arg` | `a_type`, `args=...` | single-operand mutation / argument |
| `list.replace`, `list.remove`, `map.insert`, `map.replace`, `map.remove` | `a_type`, `args=...`, `slot=S` | multi-operand mutation |
| `args.count` | `dest`, `dest_type` | argument count |
| `fail_with` | `a_type`, `args=...` | terminate with message |
| `global.load` | `dest`, `dest_type`, `slot=S`, `ty` | load global |
| `global.init` | `a`, `a_type`, `slot=S` | initialise global once |
| `global.store` | `a`, `a_type`, `slot=S` | store global |
| `collection.detach` / `collection.release` | `slot=S`, `ty` | ownership helper |
| `br` | `label=L` | unconditional branch |
| `br_cond` | `a`, `a_type` (defaults to Bool), `l1=L`, `l2=L` | conditional branch |
| `ret` | `a`, `a_type` | return (a optional) |
| `unreachable` | — | terminator for trapping paths |

The writer emits every operand as the single `args` text (comma+space
joined) for opcodes whose operands are variadic or multiple; the C reader
normalises `args` into `a_temp` / `b_temp` / `arg_temps` according to the
opcode so the verifier and backend see the layout they expect.

## 5. Losslessness

SIR 1 represents every field the verifier, optimizer, and backend read:
`op`, `dest`, `dest_type`, `a_temp`, `a_type`, `b_temp`, `b_type`, `target` /
`target2` (name / label / slot), `arg_temps`, `binop` / `unop`, and the
immediates `a_int` / `a_bool` / `a_text`.

Two fields are deliberately **not** carried:

- `a_var` — only ever written by the C builder and never read by any consumer.
- `line` — source line numbers. SIR 1 is a post-front-end format; the
  self-hosted lowering has no source-line tracking, so runtime diagnostics
  emitted from SIR-built programs report line `0`. This is a documented
  deviation: the native gate normalises the `path:NNN:` location prefix when
  comparing SIR-built output against `suru build` / `suru run`.

Consequently `suru sir-dump` reproduces `suru ir` **byte-for-byte** for the
corpus: the dump prints neither `a_var` nor `line`.

## 6. Validation

- `scripts/check-selfhost-sir.sh` (CTest `selfhost_sir`): every corpus program
  lowered by the SURU pipeline, written to SIR, read back by the SURU reader,
  re-rendered, and compared to the canonical IR (round-trip); and
  `suru sir-dump` on the same SIR compared to `suru ir` (C-read equivalence);
  plus SIR emit determinism.
- `scripts/check-selfhost-native.sh` (CTest `selfhost_native`): for every
  corpus program, emit SIR, `suru sir-build` at `-O0` and `-O1`, run the
  binary, and compare stdout / stderr / exit code against the reference binary
  built by `suru build`.
- `tests/selfhost/sir_invalid/`: malformed SIR fixtures that the C reader and
  the SURU reader must both reject, with a canonical class per fixture.
