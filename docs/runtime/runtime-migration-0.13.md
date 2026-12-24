# SURU Runtime Migration (0.13)

Status: complete (0.13). This document records the migrated subset, bridge
validation/fallback rules, exact C-reference behavior for deferred items,
and the structural-equality decision. Machine-checked by
`scripts/check-runtime-inventory.sh`.

## 1. Migrated functions in 0.13

The 0.12 migrated set remains:

| Public symbol | SURU implementation | C reference fallback | Behavior |
|---|---|---|---|
| `suru_text_of_int` | `suru_rt_text_of_int` (`runtime/suru/text.suru`) | `suru_ref_text_of_int` | Signed 64-bit decimal Text, including `0`, negatives, `INT64_MIN` |
| `suru_text_of_bool` | `suru_rt_text_of_bool` (`runtime/suru/text.suru`) | `suru_ref_text_of_bool` | `"true"` for nonzero, `"false"` for 0 |
| `suru_text_join` | `suru_rt_text_join` (`runtime/suru/text.suru`) | `suru_ref_text_join` | Concatenation of two Text operands; null cases fall back to C |
| `suru_set_union` | `suru_rt_set_union_{int,bool,text}` | `suru_ref_set_union` | Left order then unseen right items; operands unchanged |
| `suru_set_intersection` | `suru_rt_set_intersection_{int,bool,text}` | `suru_ref_set_intersection` | Left order; operands unchanged |
| `suru_set_difference` | `suru_rt_set_difference_{int,bool,text}` | `suru_ref_set_difference` | Left-minus-right in left order; operands unchanged |

New in 0.13:

| Public symbol | SURU implementation | C reference fallback | Behavior |
|---|---|---|---|
| `suru_text_at` | `suru_rt_text_at` (`runtime/suru/text.suru`) | `suru_ref_text_at` | One-code-point Text at a valid code-point index; never inspects UTF-8 after the target; source unchanged |
| `suru_set_sorted` | `suru_rt_set_sorted_{int,bool}` (`runtime/suru/set_algebra.suru`) | `suru_ref_set_sorted` | New ascending List: Int numeric; Bool false before true; source set unchanged |

### 1.1 `suru_text_at` bridge rule

The bridge dispatches to SURU only when the C reference would succeed on the
requested index:

1. `t != NULL` and `t->obj_kind == OBJ_TEXT`;
2. `index >= 0`;
3. walking UTF-8 sequences from offset 0, every sequence through the target
   code point is valid (same validation as C `utf8_sequence_length`), and the
   target code point is reached before the end of the buffer.

It then retains `t` once and calls `suru_rt_text_at(t, index)`. The SURU
implementation iterates code points with `repeat each c in t`, returns the
match, and never advances past the target (so malformed bytes after the
target do not matter, exactly like C). Any failed condition—null/non-Text,
negative index, malformed UTF-8 before/at the target, empty text, or
out-of-range index—falls back to `suru_ref_text_at(t, index, file, line)`
with the original arguments, preserving exact C diagnostics:

- `"at on a null text"`
- `"text index %lld is negative"`
- `"text is not valid UTF-8"`
- `"text index %lld out of range for text of length %lld"`

The source Text is borrowed by the caller and returned Text is owned by the
caller. No file/line is forwarded to the SURU path because it cannot error.

### 1.2 `suru_set_sorted` bridge rule

The bridge dispatches to SURU only when `set != NULL`,
`set->obj_kind == OBJ_SET`, and `elem_kind` is `SURU_KIND_INT` or
`SURU_KIND_BOOL`; it retains the set once and calls
`suru_rt_set_sorted_int` or `suru_rt_set_sorted_bool`. The new List owns its
scalar elements; the set is only read.

Fallbacks to `suru_ref_set_sorted(set)` (exact C behavior):

- null or non-set: `"sorted on a non-set"`;
- `Set of Text`: C compares raw bytes with `memcmp`; SURU has no Text
  relational operator and using migrated `suru_text_at` would re-enter the
  bridge, so C preserves exact order and invalid-byte behavior;
- other kinds (`List`, `Map`, `Set`) and any mixed-kind corruption: an empty
  or singleton non-orderable set succeeds in C (qsort is not called for
  `n <= 1`); `n > 1` emits `"sorted view requires Int, Bool, or Text"` or
  `"sorted view of mixed kinds"`.

### 1.3 Allowlisted SURU primitives

The mixed runtime object may reference only the documented public C
primitives (checked by `build-suru-runtime.sh`). New 0.13 primitive uses:

- Text iteration (for `suru_rt_text_at`): `suru_text_byte_length`,
  `suru_text_char_at_byte`, `suru_text_advance`;
- List construction/access/mutation (for sorted views and existing join):
  `suru_list_int`, `suru_list_bool`, `suru_list_text`, `suru_list_length`,
  `suru_list_at_int`, `suru_list_at_text`, `suru_list_append_int`,
  `suru_list_append_bool`, `suru_list_append_text`, `suru_list_replace_int`;
- existing Set read/add/contains/empty primitives and ownership primitives
  `suru_retain`, `suru_release`, `suru_prepare_mutation`.

The inventory gate allows the `replace` builtin in runtime units in addition
to `add`, `append`, `contains`, `gather`, `length`. No SURU unit calls a
migrated public `suru_*` name; no SURU unit accesses private layout.

## 2. Deferred items and reasons

| Item | Reason deferred |
|---|---|
| `suru_text_gather` | Existing SURU runtime units use the `gather` builtin, which lowers to public `suru_text_gather`. Migrating the public symbol would make them re-enter the bridge; a non-migrated concatenation primitive would be needed. C also uses internal text allocation/UTF-8 counting/hash logic reserved by D5. C errors: `"gather on a non-list"`, `"gather requires a List of Text"`, `"gathered text too large"`; NULL list parts count as length 0; empty list returns empty Text; no UTF-8 validation. |
| `suru_map_sorted_keys` | Typed SURU Map iteration (`repeat each k in map`) requires a concrete `Map of K to V` type; key-only dispatch would need one specialization per value kind or a new generic primitive. Text-key ordering has the same byte-order constraint as Text sets. C behavior (including empty/singleton non-orderable fallback and qsort ordering) stays authoritative. |
| `suru_set_sorted` for Text / nested kinds | No Text relational operator in SURU; Text set views stay C (see 1.2). |
| Structural equality `suru_equal_*` | Kept in C per D10; see section 3. |
| Collection mutation/construction, iteration lowering helpers, show/output, process/platform/read/argv/`fail_with` | Kept in C reference as in 0.12; not pure value transforms or require platform/COW ownership machinery. |

## 3. Structural equality semantics (C reference, kept in 0.13)

`runtime/suru_runtime.c` remains the sole implementation of
`suru_equal_int`, `suru_equal_bool`, and `suru_equal_ref`:

- `suru_equal_int(a, b)` is `a == b` on 64-bit signed values.
- `suru_equal_bool(a, b)` is `(a != 0) == (b != 0)`. Constructed Bool values
  (list/set/map elements) are normalized to 0/1 on construction.
- `suru_equal_ref(kind, a, b)` ignores `kind` and calls `object_equal(a, b)`.
  - Identity fast path: if `a == b`, returns true. Thus both NULL compare
    equal, and the same object compares equal even if `kind` is mismatched.
  - One NULL, or differing `obj_kind`, returns false.
  - Text: equal byte length and equal raw bytes (`memcmp`); not Unicode
    normalized and not UTF-8 validated.
  - List: equal lengths and element-wise ordered `v_equal`.
  - Set: equal lengths and every left element matches some right element via
    `v_equal` (unordered membership).
  - Map: equal lengths; every left key is found in the right map using the
    map's hash buckets plus structural key equality; its value equals the
    right value. Association order is irrelevant.
  - Nested containers recurse through these rules; shared/aliased children
    compare structurally (identity is only an optimization).
- Cycles cannot arise in compiled SURU values because the language types are
  finite/non-recursive; a shared DAG is safe because each recursive call
  terminates on finite value structure. The C runtime API does not enforce
  acyclicity directly (a C caller can construct a self-referential List via
  `suru_list_ref_kind` and `suru_list_append_ref`); `object_equal` is recursive
  without a runtime cycle detector, so cyclic C object graphs are outside the
  supported value model and may not terminate/stack overflow. This is the
  documented failure contract for direct-C-API cyclic graphs.
- `v_equal` first requires equal tagged `V.kind`; scalars compare normalized
  integer payloads, Text compares bytes, and List/Set/Map call
  `object_equal`.

Equality is not migrated because dynamic recursive kind dispatch and map
hash/bucket internals are reserved C internals (D5) and cannot be expressed
in the functions-only SURU runtime subset without private layout access or
new generic/recursive primitives.

## 4. SURU source subset constraints

Runtime units use only `weave` functions, `vary`/`hold`, `choose`/`when`/
`otherwise`, `repeat while`/`repeat each`, `leave repeat`, `give`, Text/List/
Set values and builtins listed in section 1.3. They contain no top-level
executable statements, no module globals, no imports/modules, no I/O, no
`fail_with`, no recursion, and no calls to migrated public `suru_*` names.

## 5. Adding a migrated function

1. Implement under `runtime/suru/` as `suru_rt_*` with no migrated public
   calls and no top-level code.
2. Add validation/retain/fallback in `runtime/runtime_bridge.c`.
3. Rename the C reference body to `suru_ref_*`, declare it in
   `runtime/runtime_internal.h`, and ensure internal callers use `suru_ref_*`.
4. Update `docs/runtime/runtime-inventory-0.13.md`, the expected `suru_rt_*`
   list/primitive allowlist in `scripts/build-suru-runtime.sh`, and
   `scripts/check-runtime-inventory.sh`.
5. Add differential values/program/error/ownership/failure-injection tests
   and run `scripts/check-runtime-differential.sh`.
