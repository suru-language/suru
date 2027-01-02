# Runtime Inventory - Version 0.21

Inventory of the exported runtime interface (`runtime/suru_runtime.h`,
interface 0.5) and its implementation layering as of v0.21.0. This file is
machine-checked by `scripts/check-runtime-inventory.sh`.

0.21 keeps the legacy 84-symbol public ABI and migration owners unchanged
(legacy compatibility path). The allocation-free bounded runtime adds the
internal bounded `map.sorted_keys` helpers
(`suru_bounded_map_try_sorted_keys` / `suru_bounded_map_sorted_keys` in
`bounded_coll.{c,h}`); no public 0.5 symbol was added, removed, or changed and
no new bounded error codes were introduced (existing capacity/header/Bool
errors apply). Candidate/legacy
runtime relocation inventory and bounded-vs-legacy categorization are in
`docs/runtime/bounded-collections-0.16.md`,
`docs/runtime/bounded-global-storage-0.16.md`,
`docs/runtime/bounded-text-runtime-0.17.md`,
`docs/runtime/utf8-bounded-operations-0.17.md`,
`docs/runtime/text-allocation-audit-0.17.md`,
`docs/runtime/borrowed-text-boundaries-0.18.md`,
`docs/runtime/bounded-list-text-0.19.md`,
`docs/runtime/text-descriptor-storage-0.19.md`,
`docs/runtime/bounded-map-set-0.20.md`,
`docs/runtime/map-set-allocation-audit-0.20.md`,
`docs/runtime/bounded-map-sorted-keys-0.21.md`,
`docs/runtime/map-sorted-keys-allocation-audit-0.21.md` and the final report.

Format: each public symbol appears on exactly one line:

```
| `suru_name` | category | owner | ownership | migration |
```

- **owner**: `C reference` (implemented in `runtime/suru_runtime.c`), or
  `bridge -> SURU` (thin C wrapper in `runtime/runtime_bridge.c` dispatching
  to a SURU-written implementation under `suru_rt_*` in the mixed archive).
- **ownership**: `scalar`, `borrow`, `owned` (returned reference is owned by
  the caller), `consume-retain` (mutation retains its argument), or `void`.
- **migration**: `migrated` (SURU implementation exists), `deferred`
  (documented in `runtime-migration-0.13.md` with a reason), or `kept-c`
  (stays in the C reference).

## Public API (84 symbols from `runtime/suru_runtime.h`)

| Symbol | Category | Owner | Ownership | Migration |
|---|---|---|---|---|
| `suru_runtime_init` | lifecycle | C reference | void | kept-c |
| `suru_runtime_shutdown` | lifecycle | C reference | void | kept-c |
| `suru_runtime_live_allocations` | lifecycle | C reference | scalar | kept-c |
| `suru_test_alloc_fail_after` | lifecycle | C reference | void | kept-c |
| `suru_runtime_set_args` | process | C reference | void | kept-c |
| `suru_args_count` | process | C reference | scalar | kept-c |
| `suru_arg_text` | process | C reference | owned | kept-c |
| `suru_fail_with` | process | C reference | borrow | kept-c |
| `suru_file_exists` | process | C reference | borrow | kept-c |
| `suru_char_code` | text | C reference | borrow | kept-c |
| `suru_retain` | reference | C reference | void | kept-c |
| `suru_release` | reference | C reference | void | kept-c |
| `suru_prepare_mutation` | reference | C reference | owned | kept-c |
| `suru_show_int` | output | C reference | scalar | kept-c |
| `suru_show_bool` | output | C reference | scalar | kept-c |
| `suru_show_text` | output | C reference | borrow | kept-c |
| `suru_show_list` | output | C reference | borrow | kept-c |
| `suru_show_map` | output | C reference | borrow | kept-c |
| `suru_show_set` | output | C reference | borrow | kept-c |
| `suru_list_length` | length | C reference | borrow | kept-c |
| `suru_map_length` | length | C reference | borrow | kept-c |
| `suru_set_length` | length | C reference | borrow | kept-c |
| `suru_text_length` | length | C reference | borrow | kept-c |
| `suru_text_from_cstr` | text | C reference | owned | kept-c |
| `suru_text_join` | text | bridge -> SURU | owned | migrated |
| `suru_text_of_int` | text | bridge -> SURU | owned | migrated |
| `suru_text_of_bool` | text | bridge -> SURU | owned | migrated |
| `suru_list_int` | list | C reference | owned | kept-c |
| `suru_list_bool` | list | C reference | owned | kept-c |
| `suru_list_text` | list | C reference | owned | kept-c |
| `suru_list_ref` | list | C reference | owned | kept-c |
| `suru_list_ref_kind` | list | C reference | owned | kept-c |
| `suru_list_at_int` | list | C reference | scalar | kept-c |
| `suru_list_at_bool` | list | C reference | scalar | kept-c |
| `suru_list_at_text` | list | C reference | owned | kept-c |
| `suru_list_at_ref` | list | C reference | owned | kept-c |
| `suru_list_append_int` | list | C reference | void | kept-c |
| `suru_list_append_bool` | list | C reference | void | kept-c |
| `suru_list_append_text` | list | C reference | consume-retain | kept-c |
| `suru_list_append_ref` | list | C reference | consume-retain | kept-c |
| `suru_list_replace_int` | list | C reference | void | kept-c |
| `suru_list_replace_bool` | list | C reference | void | kept-c |
| `suru_list_replace_text` | list | C reference | consume-retain | kept-c |
| `suru_list_replace_ref` | list | C reference | consume-retain | kept-c |
| `suru_list_remove` | list | C reference | void | kept-c |
| `suru_set_empty` | set | C reference | owned | kept-c |
| `suru_set_union` | set | bridge -> SURU | owned | migrated |
| `suru_set_intersection` | set | bridge -> SURU | owned | migrated |
| `suru_set_difference` | set | bridge -> SURU | owned | migrated |
| `suru_set_sorted` | set | bridge -> SURU | owned | migrated |
| `suru_map_sorted_keys` | map | C reference | owned | deferred |
| `suru_text_at` | text | bridge -> SURU | owned | migrated |
| `suru_text_read_file` | text | C reference | owned | kept-c |
| `suru_text_gather` | text | C reference | owned | deferred |
| `suru_text_byte_length` | text | C reference | borrow | kept-c |
| `suru_text_char_at_byte` | text | C reference | owned | kept-c |
| `suru_text_advance` | text | C reference | borrow | kept-c |
| `suru_global_uninitialized` | process | C reference | void | kept-c |
| `suru_set_at_int` | set | C reference | scalar | kept-c |
| `suru_set_at_bool` | set | C reference | scalar | kept-c |
| `suru_set_at_text` | set | C reference | owned | kept-c |
| `suru_set_at_ref` | set | C reference | owned | kept-c |
| `suru_set_add_int` | set | C reference | void | kept-c |
| `suru_set_add_bool` | set | C reference | void | kept-c |
| `suru_set_add_text` | set | C reference | consume-retain | kept-c |
| `suru_set_add_ref` | set | C reference | consume-retain | kept-c |
| `suru_set_discard_int` | set | C reference | void | kept-c |
| `suru_set_discard_bool` | set | C reference | void | kept-c |
| `suru_set_discard_text` | set | C reference | consume-retain | kept-c |
| `suru_set_discard_ref` | set | C reference | consume-retain | kept-c |
| `suru_set_contains_int` | set | C reference | scalar | kept-c |
| `suru_set_contains_bool` | set | C reference | scalar | kept-c |
| `suru_set_contains_text` | set | C reference | borrow | kept-c |
| `suru_set_contains_ref` | set | C reference | borrow | kept-c |
| `suru_map_empty` | map | C reference | owned | kept-c |
| `suru_map_contains` | map | C reference | borrow | kept-c |
| `suru_map_get` | map | C reference | owned | kept-c |
| `suru_map_insert` | map | C reference | consume-retain | kept-c |
| `suru_map_replace` | map | C reference | consume-retain | kept-c |
| `suru_map_remove` | map | C reference | void | kept-c |
| `suru_map_key_at` | map | C reference | owned | kept-c |
| `suru_equal_int` | equality | C reference | scalar | kept-c |
| `suru_equal_bool` | equality | C reference | scalar | kept-c |
| `suru_equal_ref` | equality | C reference | borrow | kept-c |

## Internal (non-public) symbols

| Symbol | Unit | Purpose |
|---|---|---|
| `suru_ref_text_of_int` | suru_runtime.c | C reference implementation of `suru_text_of_int`; fallback target and differential baseline |
| `suru_ref_text_of_bool` | suru_runtime.c | C reference implementation of `suru_text_of_bool` |
| `suru_ref_text_join` | suru_runtime.c | C reference implementation of `suru_text_join` (null-operand path stays here) |
| `suru_ref_text_at` | suru_runtime.c | C reference code-point Text access; fallback for null, non-Text, negative, malformed UTF-8, and out-of-range cases |
| `suru_ref_set_union` | suru_runtime.c | C reference set union (non-set, null, mismatched-kind, and non-Int/Bool/Text fallback) |
| `suru_ref_set_intersection` | suru_runtime.c | C reference set intersection (same fallback conditions) |
| `suru_ref_set_difference` | suru_runtime.c | C reference set difference (same fallback conditions) |
| `suru_ref_set_sorted` | suru_runtime.c | C reference sorted set view; fallback for Text, non-orderable kinds, null/non-set, and nested-kind behavior |
| `suru_bounded_map_try_sorted_keys` | bounded_coll.c | bounded Map sorted-keys try API (allocation-free insertion sort; validates map, flags, output, capacity) |
| `suru_bounded_map_sorted_keys` | bounded_coll.c | strict bounded Map sorted-keys wrapper calling `suru_bounded_fail` on error |
| `suru_rt_text_of_int` | SURU (`runtime/suru/text.suru`) | migrated implementation emitted as `@suru_rt_text_of_int` |
| `suru_rt_text_of_bool` | SURU (`runtime/suru/text.suru`) | migrated implementation |
| `suru_rt_text_join` | SURU (`runtime/suru/text.suru`) | migrated implementation |
| `suru_rt_text_at` | SURU (`runtime/suru/text.suru`) | migrated code-point Text access for prevalidated inputs |
| `suru_rt_digit_text` | SURU (`runtime/suru/text.suru`) | helper: single-digit Text |
| `suru_rt_text_digits_low_first` | SURU (`runtime/suru/text.suru`) | helper: non-negative decimal digits |
| `suru_rt_text_digits_negative` | SURU (`runtime/suru/text.suru`) | helper: negative decimal digits (INT64_MIN-safe) |
| `suru_rt_set_union_int/bool/text` | SURU (`runtime/suru/set_algebra.suru`) | migrated typed set union |
| `suru_rt_set_intersection_int/bool/text` | SURU (`runtime/suru/set_algebra.suru`) | migrated typed set intersection |
| `suru_rt_set_difference_int/bool/text` | SURU (`runtime/suru/set_algebra.suru`) | migrated typed set difference |
| `suru_rt_set_sorted_int` | SURU (`runtime/suru/set_algebra.suru`) | migrated ascending Int sorted view (insertion sort) |
| `suru_rt_set_sorted_bool` | SURU (`runtime/suru/set_algebra.suru`) | migrated ascending Bool sorted view (false before true) |
| `checked_alloc`/`checked_free` | runtime_platform.c | allocation accounting and simulated failure |
| `runtime_error` | runtime_platform.c | diagnostic termination |

## Callers of migrated entry points

- C backend (`compiler/src/backend/backend.c`): `suru_text_of_int`,
  `suru_text_of_bool`, `suru_text_join`, `suru_text_at`, `suru_set_union`,
  `suru_set_intersection`, `suru_set_difference`, `suru_set_sorted`.
- LLVM backend ABI declarations (`compiler/selfhost/backend/llvm/runtime_abi.suru`)
  and instruction emitters (`misc.suru`, `collections.suru`): same set of
  public symbols.
- Runtime internals: `suru_runtime.c` calls its own `suru_ref_*` reference
  functions directly, never the migrated public wrappers, so the mixed build
  cannot recurse back through the bridge.

## Internal callers of migrated symbols

`runtime/suru_runtime.c` has no calls to the migrated public names; the
reference bodies are `suru_ref_*`. `runtime/runtime_bridge.c` is the only
caller of `suru_rt_*`, and only under `SURU_RUNTIME_USE_SURU`.

## 0.13 migration notes

- `suru_text_at`: bridge prevalidates Text kind, non-negative index, valid
  UTF-8 up to and including the target code point, and in-range index, then
  retains the input and calls `suru_rt_text_at`. Everything else falls back to
  `suru_ref_text_at` with original arguments, preserving exact diagnostics.
- `suru_set_sorted`: bridge dispatches Int and Bool element kinds only,
  retaining the set before `suru_rt_set_sorted_{int,bool}`. Text element kinds
  (byte-lexicographic ordering), null/non-set, mixed/unsupported element kinds,
  and empty/singleton non-orderable sets fall back to `suru_ref_set_sorted`.
- `suru_text_gather` and `suru_map_sorted_keys` remain C reference; reasons
  are recorded in `runtime-migration-0.13.md`.
- `suru_equal_*` remain C reference; exact semantics are recorded in
  `runtime-migration-0.13.md` and the 0.13 decision record.

## 0.17 bounded Text internal symbols (non-public)

These live in `runtime/bounded/bounded_text.{c,h}` and
`runtime/platform/process_boundary.c`, are compiled into
`libsuru-bounded-runtime.a` only, and are never part of the 0.5 public ABI:

| Symbol | Unit | Purpose |
|---|---|---|
| `suru_bounded_text_try_validate` | bounded_text.c | descriptor field/kind/capacity validation (`SURU_BND_ERR_INVALID_TEXT`) |
| `suru_bounded_text_try_len` | bounded_text.c | Unicode scalar length (descriptor `scalar_len`) |
| `suru_bounded_text_try_byte_len` | bounded_text.c | exact UTF-8 byte length |
| `suru_bounded_text_try_at` | bounded_text.c | code-point index -> non-owning one-scalar view (`kind=3`); bounds/invalid UTF-8 errors |
| `suru_bounded_text_try_char_at_byte` | bounded_text.c | byte offset -> one-scalar view (iteration); boundary/UTF-8 errors |
| `suru_bounded_text_try_advance` | bounded_text.c | next scalar byte offset from a boundary; invalid boundary rejected |
| `suru_bounded_text_try_equal` | bounded_text.c | byte-length + raw-byte equality |
| `suru_bounded_text_try_join` | bounded_text.c | copy two descriptors into a supplied stack buffer with capacity check; failure preserves buffer/out |
| `suru_bounded_text_try_of_int` | bounded_text.c | decimal Int -> stack buffer (INT64_MIN/MAX-safe); capacity check |
| `suru_bounded_text_try_of_bool` | bounded_text.c | `true`/`false` -> stack buffer; capacity check |
| `suru_bounded_text_*` (strict) | bounded_text.c | strict wrappers calling `suru_bounded_fail` on failure |
| `suru_bounded_show_text` | process_boundary.c | allocation-free show of exact Text bytes + newline |

Bounded error codes added in `runtime/bounded/bounded_runtime.h`:
`SURU_BND_ERR_TEXT_INDEX` (14, text index out of range),
`SURU_BND_ERR_TEXT_BUFFER_EXHAUSTED` (15, text buffer exhausted),
`SURU_BND_ERR_INVALID_UTF8` (16, invalid UTF-8 text),
`SURU_BND_ERR_INVALID_TEXT` (17, invalid text descriptor/view),
`SURU_BND_ERR_TEXT_CAPACITY_OVERFLOW` (18, invalid text capacity/overflow).
`BND_TEXT_MAX_CAP` is 1 MiB. None of these are exported by the legacy
`libsuru-runtime.a` public ABI.

## 0.18 bounded runtime internal symbol

| Symbol | Unit | Purpose |
|---|---|---|
| `suru_bounded_text_try_copy` | bounded_text.c | validate source descriptor, copy 40-byte descriptor to non-null caller storage (null dst/self rules), fail without destination write |
| `suru_bounded_text_copy` | bounded_text.c | strict wrapper calling `suru_bounded_fail` on failure |

Borrowed Text parameters and caller-owned return descriptors use the existing
40-byte `SuruBoundedText` layout; the legacy public ABI (84 symbols) and
`SURU_BND_ERR_*` codes 14..18 from 0.17 are unchanged. `suru_bounded_text_copy`
is compiled into `libsuru-bounded-runtime.a` only and is not exported by
`libsuru-runtime.a`.

## 0.19 bounded List of Text internal symbols

`runtime/bounded/bounded_list_text.{c,h}` (allocation-free, internal, linked
only into `libsuru-bounded-runtime.a`):

| Symbol | Purpose |
|---|---|
| `suru_bounded_list_text_try_init` / `_init` | validate header/cap/count and every element before writing; header last |
| `suru_bounded_list_text_try_len` / `_len` | descriptor count |
| `suru_bounded_list_text_try_at` / `_at` | bounds + full element validation; copy descriptor into caller slot |
| `suru_bounded_list_text_try_append` / `_append` | validate + capacity check + copy + len update |
| `suru_bounded_list_text_try_replace` / `_replace` | bounds + validate + copy |
| `suru_bounded_list_text_try_remove` / `_remove` | bounds + shift + zero vacated slot + len decrement |
| `suru_bounded_list_text_try_equal` / `_equal` | validate both lists/elements and compare lengths/bytes |
| `suru_bounded_text_try_validate_full` / `suru_bounded_text_validate_full` | strict UTF-8 + scalar-length descriptor validation (in `bounded_text.{c,h}`) |

Existing bounded error codes are reused (bounds, capacity exhausted, invalid
capacity/access/element/text/UTF-8) for List of Text; no new codes or public
symbols in 0.19. Legacy `libsuru-runtime.a` ABI remains 84 `suru_*` symbols.

## 0.20 bounded Map/Set internal symbols

`runtime/bounded/bounded_coll.{c,h}` (allocation-free, internal, linked only
into `libsuru-bounded-runtime.a`; no public 0.5 symbol):

| Symbol | Purpose |
|---|---|
| `suru_bounded_map_try_init` / `_init` | validate flags/cap, write `{len=0, cap}` |
| `suru_bounded_map_try_len` / `_len` | entry count |
| `suru_bounded_map_try_contains` / `_contains` | key membership (`key_bool`) |
| `suru_bounded_map_try_get` / `_get` | value lookup; missing key error |
| `suru_bounded_map_try_insert` / `_insert` | reject duplicate key / capacity exhaustion; append pair |
| `suru_bounded_map_try_replace` / `_replace` | update existing key value; missing key error |
| `suru_bounded_map_try_remove` / `_remove` | missing key error; shift later pairs left |
| `suru_bounded_map_try_key_at` / `_key_at` | bounds-checked key by insertion index |
| `suru_bounded_map_try_equal` / `_equal` | unordered key/value equality over both maps |
| `suru_bounded_set_try_init` / `_init` | validate flag/cap, write `{len=0, cap}` |
| `suru_bounded_set_try_len` / `_len` | element count |
| `suru_bounded_set_try_contains` / `_contains` | element membership |
| `suru_bounded_set_try_add` / `_add` | add if absent; capacity exhaustion error |
| `suru_bounded_set_try_discard` / `_discard` | remove if present, shift left; absent is no-op |
| `suru_bounded_set_try_at` / `_at` | bounds-checked element by insertion index |
| `suru_bounded_set_try_equal` / `_equal` | unordered equality over both sets |
| `suru_bounded_set_try_union` / `_union` | unique union into caller capacity |
| `suru_bounded_set_try_intersection` / `_intersection` | unique intersection |
| `suru_bounded_set_try_difference` / `_difference` | unique difference |
| `suru_bounded_set_try_sorted` / `_sorted` | ascending int/bool list into caller capacity |

0.20 bounded error codes added to `runtime/bounded/bounded_runtime.h` and
`runtime/platform/process_boundary.c`:
`SURU_BND_ERR_MAP_DUPLICATE_KEY` (19, `bounded runtime: duplicate map key`),
`SURU_BND_ERR_MAP_MISSING_KEY` (20, `bounded runtime: map key missing`).
Other failures reuse existing bounded codes (bounds, capacity exhausted,
invalid capacity/access/element). No heap symbols; legacy
`libsuru-runtime.a` ABI remains 84 `suru_*` symbols.
