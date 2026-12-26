# Text Capacity Inference - Version 0.17

Status: implemented slice (prototype). Compiler-inferred fixed capacities and
stack-frame accounting for bounded Text (`join`, `text_of`, views).

## Maximum byte bound per value

| Expression | Max byte bound | Notes |
|---|---|---|
| `text{...}` literal | exact UTF-8 byte length | static descriptor; empty = 0 |
| `at` / iteration character | 4 | UTF-8 max scalar encoding |
| `join(a, b)` | `bound(a) + bound(b)` | checked sum; `text-capacity-overflow` if `> 1048576` |
| `text_of` Int | 20 | `-9223372036854775808` is 20 bytes |
| `text_of` Bool | 5 | `false` is 5 bytes (`true` 4) |
| `text_of` Text | source bound | identity |
| binding load | max over all stores to the slot | may enable later joins |
| global literal load | exact literal byte length | from the `global.init` source `const.text` |
| unknown | rejected | `text-capacity-unknown` |

## Capacity inference algorithm

- Temp bounds are derived from the defining instruction (`const.text`,
  `text.join`, `text.of`, `text.at`/`text.char_at_byte`, `load`,
  `global.load`) with a recursion-depth cap.
- Slot bounds are the maximum bound over every Text `store` (or
  `global.init`) to that slot; any store with an unknown bound makes the
  slot bound unknown.
- A **cycle guard** rejects self-referential capacity growth: when deriving a
  slot bound, encountering a load of the slot currently being derived yields
  unknown, so `set t to join(t, ...)` fails closed as `text-capacity-unknown`
  (arbitrary dynamic capacity growth is unsupported). Rebinding among
  independently bounded values (literals, joins of literals) works.
- Both the C verifier (`bounded.c`: `bnd_text_temp_bound`/
  `bnd_text_slot_bound`) and the SURU verifier (`ownership/lifetimes.suru`:
  `bnd_text_temp_bound`/`bnd_text_slot_bound`) implement the same rules,
  including the cycle guard.

## Stack frame accounting

Every bounded Text construction charges frame bytes:
`text.at` and `text.char_at_byte` +40 (descriptor), `text.join` +`cap + 40`,
`text.of` Int +60 (`20 + 40`), Bool +45 (`5 + 40`); literals, loads, stores,
`show`, equality, `text.byte_len`, `text.advance` and releases charge 0.
List frames from 0.15/0.16 are accounted as before. Frame bytes are summed
per function and checked against the shared `--bounded-stack-limit` (default
1 MiB, CLI range 1..1 GiB); overflow is `stack-limit-exceeded`, invalid
limits are `invalid-stack-limit`. Exact boundaries agree across backends:
`text_join_chain` total 90 bytes (90 accepted, 89 rejected),
`text_join` total 234 bytes (234 accepted, 233 rejected).

## Runtime length checks

Compile-time bounds are conservative maxima, not exact lengths. The runtime
always validates the actual result against the allocated capacity before
publishing it: `join`/`text_of` compute actual length, reject `total > cap`
with `text buffer exhausted` *before* writing, leave the output descriptor
zeroed and the destination buffer untouched, and never expose a partial
Text. Callers keep the previous binding usable on failure.

## Caveats

- Bounds may over-estimate (e.g. a join of two literals allocates the exact
  sum; a `text_of` Int always reserves 20 bytes). Under-estimation cannot
  occur for supported constructors, and the runtime double-checks lengths.
- `at` always reserves 4 bytes for its view; iteration views are 4-byte
  descriptors regardless of the scalar.
- `BND_TEXT_MAX_CAP` is 1 MiB; capacity arithmetic is checked for overflow
  (`text-capacity-overflow`).
