# Bounded Text IR - Version 0.17

Status: implemented slice (compiler-internal prototype). No SIR 1 change and
no SIR 2. Bounded Text metadata is a compiler-internal side model; bounded
mode requires `.suru` source because SIR 1 lacks provenance/type metadata.

## IR operations used

Bounded Text reuses the existing Text IR ops (all Text types remain `ptr`):

| IR op | Bounded lowering |
|---|---|
| `const.text` | pointer to compiler-emitted static descriptor (`kind=1`, exact byte/scalar lengths); no legacy text constructor |
| `text.at` | runtime `suru_bounded_text_at`; one-scalar view (`kind=3`); frame +40 |
| `text.char_at_byte` | runtime `suru_bounded_text_char_at_byte`; iteration view (`kind=4` in verifier); frame +40 |
| `text.advance` | runtime `suru_bounded_text_advance`; returns next boundary |
| `text.byte_len` | runtime `suru_bounded_text_byte_len` |
| `collection.len` (Text) | runtime `suru_bounded_text_len` (scalar count) |
| `text.join` | runtime `suru_bounded_text_join` into a stack buffer sized by inferred capacity; frame +cap+40 |
| `text.of` (Int/Bool) | runtime `suru_bounded_text_of_int/bool` into stack buffer (20 / 5 bytes); frame +cap+40 |
| `text.of` (Text) | identity on descriptor |
| `binop eq`/`ne` (Text) | runtime `suru_bounded_text_equal`; byte-length + raw bytes |
| `show` (Text) | `suru_bounded_show_text` (exact bytes + newline) |
| `load`/`store` (Text) | load/store the 40-byte descriptor pointer; no retain/release |
| `global.init`/`global.load` (Text) | direct static descriptor pointer/init; immutable literal only, no legacy guards |
| `collection.detach`/`collection.release` (Text) | deterministic no-op |
| `repeat each` (Text) | hidden snapshot slot, hidden byte-index slot, loop-variable slot; `text.byte_len` bound, `text.advance` step, `text.char_at_byte` per iteration |

## Metadata side model

- C: `compiler/src/ir/bounded.c` holds per-function Text kind/bound maps
  (`bnd_text_temp_kind`, `bnd_text_slot_kind`, bound derivation) and the
  bounded error classes.
- SURU: `compiler/selfhost/ownership/{storage,lifetimes,escapes}.suru` hold
  equivalent kind/bound maps (`bnd_tkind`, `bnd_skind`, `bnd_text_*_bound`)
  and the same classes.
- Neither adds fields to SIR 1; SIR-built modules cannot enter bounded mode.

## Static literal emission and dedup

- Both backends deduplicate identical literal byte strings: repeated
  `text{a}` references share one read-only byte constant and one static
  descriptor (verified in `text_literal.ll`: a single `@.str.N` for `"a"`,
  one `@btext.N` descriptor `{ptr bytes, byte_len, scalar_len, 0, 1}`).
- Descriptor layout/size/alignment (40 bytes, align 8) matches the C runtime
  `SuruBoundedText` exactly in both backends.
- The SURU backend emits `@btext.k` for every string-pool constant in bounded
  mode; this includes one extra unused descriptor for the diagnostic source
  filename (pool index 0), which is harmless and deterministic.
- Emission is deterministic: two runs produce byte-identical LLVM IR
  (`check-bounded-memory.sh` section 14).

## Backends

- C reference backend (`compiler/src/backend/backend.c`): bounded literal
  data/descriptor globals, stack descriptor/buffer allocas with inferred
  capacity/frame checks, bounded `at`/length/byte_len/char_at_byte/advance/
  equality/join/text_of/show, immutable literal Text globals, no legacy Text
  calls; legacy non-bounded output unchanged.
- SURU-written LLVM backend (`compiler/selfhost/backend/llvm/`):
  `text.suru` (fixed-point capacity prepass), `runtime_abi.suru` (bounded
  declarations/arg types), `writer.suru` (descriptor constants),
  `instructions.suru` (`const.text` binding), `misc.suru` (show/eq/text ops),
  `collections.suru` (Text len), `functions.suru` (calls `llvm_btext_prepare`).
- Both emit the same bounded runtime symbols and link only
  `libsuru-bounded-runtime.a`; native outputs match over the 11 valid Text
  programs (`opt -passes=verify`, `llc`, `cc`, run, compare).

## Error mapping

Runtime codes (`SURU_BND_ERR_*`) map to canonical bounded classes observed by
the verifier/harness: `text index out of range`, `text buffer exhausted`,
`invalid UTF-8 text`, `invalid text descriptor/view`,
`text-capacity-overflow`; compile-time classes include `invalid-utf8-literal`,
`text-capacity-unknown`, `text-capacity-overflow`, `unknown-storage`,
`storage-escape`, `bounded-unsupported`, `stack-limit-exceeded`.

## Limitations

No `char_code` lowering for bounded Text, no Text collection or
`read_text`/process/argv Text lowering, no Text function parameter/return
passing, no dynamic capacity growth, no SIR 2 interchange. The IR model's
snapshot `load` records carry the type in `dest_type` (not `a_type`), which
the verifiers account for explicitly.
