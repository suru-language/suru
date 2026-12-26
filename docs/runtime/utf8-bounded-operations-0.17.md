# UTF-8 Bounded Operations - Version 0.17

Status: implemented slice. Summarizes the allocation-free UTF-8 helpers in
`runtime/bounded/bounded_text.c` and their exact semantics.

## Validator (`bnd_utf8_seq`)

Returns the sequence length (1..4) and rejects (status 0 / error):

- `rem == 0` or null pointer;
- leading byte `10xxxxxx` or `11111xxx`;
- truncated sequence (`n > rem`);
- continuation byte not matching `10xxxxxx`;
- overlong 2/3/4-byte encodings;
- UTF-16 surrogate code points U+D800..U+DFFF;
- code points above U+10FFFF.

This mirrors the legacy runtime's `utf8_sequence_length` so bounded and legacy
scalar segmentation agree (validated by the legacy-vs-bounded output
differential).

## Operation matrix

| Operation | Input validation | Success output | Failure codes |
|---|---|---|---|
| `validate` | field/kind/capacity invariants | `SURU_BND_OK` | `INVALID_TEXT` |
| `len` | validate | `scalar_len` | validate errors |
| `byte_len` | validate | `byte_len` | validate errors |
| `at(t,i)` | validate; `i >= 0`; scan scalars from byte 0 | view `{bytes+off, seq, 1, 0, 3}` | `TEXT_INDEX` (negative/out of range), `INVALID_UTF8` (bad sequence before/at target) |
| `char_at_byte(t,off)` | validate; `0 <= off < byte_len` | view at `off` | `TEXT_INDEX` (range), `INVALID_UTF8` (bad sequence at `off`) |
| `advance(t,off)` | validate; boundary at `off` | `off + seq` | `TEXT_INDEX`, `INVALID_UTF8` |
| `equal(a,b)` | validate both | `1` iff same `byte_len` and raw bytes | validate errors |
| `join(a,b,buf,cap)` | validate both; `0<=cap<=1MiB`; `total = byte_len(a)+byte_len(b)` | `{buf, total, scalar_sum, cap, 2}` | `INVALID_CAPACITY` (bad cap/out), `TEXT_CAPACITY_OVERFLOW`, `TEXT_BUFFER_EXHAUSTED` (before copy), `INVALID_ACCESS` (null buf when non-empty) |
| `of_int(v,buf,cap)` | need = decimal length (`-9223372036854775808` = 20) | `{buf, len, len, cap, 2}` | `TEXT_BUFFER_EXHAUSTED` if `need > cap` |
| `of_bool(v,buf,cap)` | need = 5 (`false`) / 4 (`true`) | `{buf, len, len, cap, 2}` | `TEXT_BUFFER_EXHAUSTED` |

On failure, `try_*` functions zero the output descriptor and do not write
the destination buffer; strict wrappers terminate via `suru_bounded_fail`.

## Non-ASCII iteration walk (example `café😀`)

bytes = 9, scalars = 5. Offsets advanced: 0→1 (`c`), 1→2 (`a`), 2→3 (`f`),
3→5 (`é`, 2 bytes, U+00E9), 5→9 (`😀`, 4 bytes, U+1F600). `char_at_byte` at
each boundary yields a one-scalar view; an offset inside a sequence (e.g. 4)
is rejected as `invalid UTF-8` by `advance`/`char_at_byte` boundary check (the
byte at 4 is a continuation byte, not a valid scalar start).

## Limits

1 MiB maximum descriptor length/capacity (`BND_TEXT_MAX_CAP`); `at` is O(i)
code points; iteration is O(n). Arbitrary substrings/slicing are not part of
the 0.17 subset. Literal UTF-8 is validated at compile time; runtime views
validate sequences when accessed.
