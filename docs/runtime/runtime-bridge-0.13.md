# Runtime Bridge (0.13)

Status: complete (0.13). `runtime/runtime_bridge.c` preserves the public
`suru_*` ABI while dispatching migrated entry points to SURU-written code in
the mixed archive and to C reference bodies in the C-only archive.

## 1. Structure

- Compiled in C-only mode: every wrapper calls its `suru_ref_*` or direct C
  implementation; no `SURU_RUNTIME_USE_SURU` code is active.
- Compiled in mixed mode (`-DSURU_RUNTIME_USE_SURU`): migrated wrappers
  validate inputs, retain borrowed reference operands, and call `suru_rt_*`;
  unsupported/error cases call `suru_ref_*` with original arguments.
- `runtime_bridge.c` is the only caller of `suru_rt_*`. SURU units never call
  migrated public `suru_*` symbols, preventing wrapper re-entry.

## 2. Migrated wrappers (0.13)

| Public wrapper | Validation before SURU | Retain | SURU target | Fallback |
|---|---|---|---|---|
| `suru_text_of_int` | always eligible | none | `suru_rt_text_of_int` | C-only build `suru_ref_text_of_int` |
| `suru_text_of_bool` | always eligible (normalizes to 0/1) | none | `suru_rt_text_of_bool` | C-only |
| `suru_text_join` | both non-null (null cases fallback) | both | `suru_rt_text_join` | `suru_ref_text_join` |
| `suru_text_at` | non-null `OBJ_TEXT`, `index >= 0`, valid UTF-8 through target, target in range | `t` | `suru_rt_text_at` | `suru_ref_text_at` with original `file,line` |
| `suru_set_union/intersection/difference` | both non-null `OBJ_SET`, equal `elem_kind` in {Int,Bool,Text} | both | typed `suru_rt_set_*` | `suru_ref_set_*` |
| `suru_set_sorted` | non-null `OBJ_SET`, `elem_kind` in {Int,Bool} | `set` | `suru_rt_set_sorted_{int,bool}` | `suru_ref_set_sorted` |

### `suru_text_at` prevalidation

`bridge_text_at_valid` mirrors the C reference scan exactly:

- rejects null/non-Text and negative indices (fallback emits those diagnostics
  in C order);
- walks UTF-8 sequence lengths from offset 0 using a static copy of the C
  `utf8_sequence_length` rules (lead byte, continuation bytes, overlong,
  surrogate, > U+10FFFF);
- returns valid as soon as `cp == index` before inspecting later bytes, so
  malformed trailing data after the target follows C's lazy behavior;
- returns invalid for malformed data before/at the target or if the scan
  ends without reaching the target (fallback emits `"text is not valid UTF-8"`
  or the out-of-range message with C's code-point count).

The helper is static to the bridge (not exported) and does not add a public
primitive. It reads private Text fields because the bridge is compiled with
`runtime_internal.h`; SURU units never access layout.

### `suru_set_sorted` prevalidation

Dispatches only Int and Bool element kinds. `Set of Text` and every other
kind fall back to C to preserve byte ordering, qsort calls for `n <= 1`, and
exact error strings (`"sorted view requires Int, Bool, or Text"` / `"sorted
view of mixed kinds"`). Null/non-set falls back to `"sorted on a non-set"`.

## 3. Error preservation

Fallback paths are invoked with the original arguments, including `file` and
`line` for `suru_text_at`; they retain nothing. The mixed runtime object calls
only documented public C primitives (see `runtime-migration-0.13.md` §1.3);
undefined-symbol, expected-`suru_rt_*`, no-main/library, and public ABI gates
run in `scripts/build-suru-runtime.sh`.

## 4. Deferred wrappers

`suru_text_gather` and `suru_map_sorted_keys` have no bridge wrapper and
remain direct C implementations. Their deferral reasons and exact C behavior
are in `runtime-migration-0.13.md` §2.
