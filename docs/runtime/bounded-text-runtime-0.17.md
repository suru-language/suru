# Bounded Text Runtime - Version 0.17

Status: implemented slice. `runtime/bounded/bounded_text.{c,h}` and
extensions in `runtime/platform/process_boundary.c`, compiled only into
`libsuru-bounded-runtime.a`. No public 0.5 ABI change (84 symbols unchanged).

## Internal descriptor ABI

```c
typedef struct SuruBoundedText {
    const unsigned char *bytes;
    long long byte_len;
    long long scalar_len;
    long long capacity;
    long long kind; /* 1=static literal, 2=stack-owned, 3=view */
} SuruBoundedText;
```

Size 40 bytes, alignment 8; matches the compiler-emitted descriptor constants
and `backend.c`/`text.suru` allocas.

## API

Allocation-free runtime functions (all validate the descriptor first):

- `suru_bounded_text_try_validate(t)`: field/kind/capacity invariants
  (`byte_len <= 1 MiB`, `scalar_len <= byte_len`, `capacity` rules by kind,
  non-null bytes when `byte_len > 0`).
- `suru_bounded_text_try_len(t, *out)` / `try_byte_len(t, *out)`.
- `suru_bounded_text_try_at(t, index, *out)`: Unicode scalar index ->
  one-scalar view (`kind=3`).
- `suru_bounded_text_try_char_at_byte(t, offset, *out)` / `try_advance`.
- `suru_bounded_text_try_equal(a, b, *out)`: byte-length + raw-byte compare.
- `suru_bounded_text_try_join(a, b, buf, cap, *out)`: validates operands,
  rejects overflow (`TEXT_CAPACITY_OVERFLOW`) and `total > cap`
  (`TEXT_BUFFER_EXHAUSTED`) before copying; on failure `*out` is zeroed and
  `buf` untouched.
- `suru_bounded_text_try_of_int(value, buf, cap, *out)`: INT64_MIN/MAX-safe
  decimal (20 bytes max).
- `suru_bounded_text_try_of_bool(value, buf, cap, *out)`: `true`/`false`.
- Strict wrappers (`suru_bounded_text_validate/len/byte_len/at/char_at_byte/
  advance/equal/join/of_int/of_bool`) call `suru_bounded_fail(code)` on a
  non-OK status (canonical diagnostic + exit 1).

## Show

`suru_bounded_show_text(t)` (in `process_boundary.c`) validates the descriptor
and writes the exact bytes followed by a newline through the bounded platform
write boundary; empty Text prints a newline. No stdio/heap is used. Text
error messages added to the bounded platform diagnostic boundary:
`text index out of range`, `text buffer exhausted`, `invalid UTF-8 text`,
`invalid text descriptor/view`, `invalid text capacity/overflow`.

## Error codes (`runtime/bounded/bounded_runtime.h`)

| Code | Value | Message |
|---|---|---|
| `SURU_BND_ERR_TEXT_INDEX` | 14 | text index out of range |
| `SURU_BND_ERR_TEXT_BUFFER_EXHAUSTED` | 15 | text buffer exhausted |
| `SURU_BND_ERR_INVALID_UTF8` | 16 | invalid UTF-8 text |
| `SURU_BND_ERR_INVALID_TEXT` | 17 | invalid text descriptor/view |
| `SURU_BND_ERR_TEXT_CAPACITY_OVERFLOW` | 18 | invalid text capacity/overflow |

`BND_TEXT_MAX_CAP` is `1048576` (1 MiB).

## Allocation-free guarantees

- No `malloc`/`calloc`/`realloc`/`free` and no legacy `suru_text_*`/retain/
  release/COW object calls (`nm -u libsuru-bounded-runtime.a` audit in
  `check-bounded-memory.sh` section 5; binaries linked with
  `--wrap=malloc/calloc/realloc/free` run the Text success and failure paths
  cleanly).
- `try_*` APIs preserve failure state: outputs zeroed, buffers untouched,
  no partial Text published.
- Startup/libc/allocator guard code and the compiler host are outside the
  allocation-free guarantee (see `text-allocation-audit-0.17.md`).

## Unit tests

`tests/bounded/test_bounded_runtime.c` (`bounded_runtime` CTest, ASan/UBSan/
LSan build option) covers: descriptor validation, scalar/byte length,
multibyte `at`, invalid UTF-8, invalid boundaries, iteration walk, equality,
join (exact capacity, exhaustion preservation), `of_int` extremes and
capacity failure, `of_bool` true/false and capacity failure (124 checks).
