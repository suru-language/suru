# UTF-8 View Model - Version 0.17

Status: implemented slice. Describes the bounded Text byte/scalar model and
allocation-free view operations added in 0.17.

## Byte length vs scalar length

- `byte_len` is the exact UTF-8 encoded byte count of the text. It is the
  unit of every memory/buffer check and of `text.byte_len` used by iteration.
- `scalar_len` is the Unicode scalar (code point) count. It is what the
  language-level `length` reports (`invoke length using some_text`).
- For empty Text both are 0. For `café😀`: bytes = 9, scalars = 5.

The descriptor carries both explicitly; no operation relies on NUL
termination for length.

## Strict UTF-8 scanner (matches legacy scalar semantics)

Encoding rules (identical to the legacy runtime's `utf8_sequence_length`):

| Leading byte | Sequence | Valid code-point range |
|---|---|---|
| `0xxxxxxx` | 1 byte | U+0000..U+007F |
| `110xxxxx` | 2 bytes | U+0080..U+07FF (reject overlong `< U+0080`) |
| `1110xxxx` | 3 bytes | U+0800..U+FFFF (reject overlong `< U+0800`) |
| `11110xxx` | 4 bytes | U+10000..U+10FFFF (reject overlong `< U+10000`, `> U+10FFFF`) |

Rejected everywhere: bad leading byte (`10xxxxxx`, `11111xxx`), bad
continuation byte (not `10xxxxxx`), truncated sequence, UTF-16 surrogates
(U+D800..U+DFFF), values above U+10FFFF. Compile-time literal validation
rejects the same set (`invalid-utf8-literal` in the C verifier); the SURU
lexer rejects non-UTF-8 source files before verification.

## Operations and view semantics

- `at(t, i)` (`invoke at using t, i`): `i` is a Unicode scalar index
  (`0 <= i < scalar_len`). Scans from the start to the `i`-th code-point
  boundary, validates its sequence, returns a non-owning descriptor pointing
  into `t.bytes` with `byte_len = sequence length`, `scalar_len = 1`,
  `capacity = 0`, `kind = 3`. `i < 0` or `i >= scalar_len` (including empty
  Text) is `text index out of range`; a malformed sequence encountered while
  scanning is `invalid UTF-8 text`.
- `length(t)`: returns `scalar_len` from the descriptor (O(1)); validates the
  descriptor first.
- Iteration (`repeat each`): the compiler stores a snapshot descriptor and
  walks byte offsets from 0 using `text.byte_len` (bound), `text.advance` (next
  boundary), and `text.char_at_byte` (one-scalar view at the boundary). The
  loop variable holds a kind-3 view replaced each iteration; empty Text runs
  zero times; `skip repeat`/`leave repeat` are handled by the normal loop
  control-flow lowering. No per-character allocation occurs.
- `char_at_byte(t, offset)`: requires `0 <= offset < byte_len` and a valid
  scalar starting at `offset`; otherwise `text index out of range` /
  `invalid UTF-8 text`.
- `advance(t, offset)`: requires the same boundary conditions and returns
  `offset + sequence_length`.
- Equality: equal iff `byte_len` matches and the raw bytes are equal.

## Runtime error categories

| Condition | Runtime code | Compiler class where applicable |
|---|---|---|
| scalar/byte index out of range | `SURU_BND_ERR_TEXT_INDEX` (14) | `text-index-out-of-range` (documented mapping) |
| buffer capacity exceeded | `SURU_BND_ERR_TEXT_BUFFER_EXHAUSTED` (15) | `text-buffer-exhausted` |
| invalid UTF-8 sequence | `SURU_BND_ERR_INVALID_UTF8` (16) | `invalid-utf8-view` (mapping) |
| bad descriptor | `SURU_BND_ERR_INVALID_TEXT` (17) | `invalid-text-capacity` / `invalid-text` |
| capacity overflow | `SURU_BND_ERR_TEXT_CAPACITY_OVERFLOW` (18) | `text-capacity-overflow` |

The strict runtime wrappers convert a non-OK `try_*` status into
`suru_bounded_fail(code)`, which reports the canonical message through the
bounded platform boundary and exits with status 1. `try_*` APIs leave the
output descriptor zeroed and destination buffer untouched on failure.

## Limits and caveats

All bounded Text lengths/capacities are capped at 1 MiB (`BND_TEXT_MAX_CAP`).
`at` scans from the start of the text (O(i) code points); iteration is O(n)
over all code points. Views are single-scalar only; arbitrary substrings are
deferred (no `text.slice` in the 0.17 subset).
