# Runtime Memory Lifecycle and Ownership Inventory (0.14)

Status: 0.14.0. Companion to the 0.14 runtime inventory. Audits allocation,
reference management, COW mutation, errors and shutdown in the 0.13/0.14 C
runtime; 0.14 adds validation/guards/debug instrumentation without changing
the public ABI or object ownership model.

## 1. Object kinds and layouts (`runtime/runtime_internal.h`)

| Kind | Payload allocation | Children | Initial refs | Retain/release |
|---|---|---|---|---|
| Text | inline bytes after `SuruObject` header (`text_alloc_raw`) | none | 1 | refs++/--; free one block at 0 |
| List | `object_new(OBJ_LIST)` + `seq.items` array grown by `seq_grow` | ref-typed V elements retained | 1 | release children then items array and object |
| Set | same seq storage; elem_kind | ref-typed elements | 1 | as List |
| Map | object + `entries` array + `buckets` array | key/value ref V retained | 1 | release entry keys/vals, entries/buckets, object |

Scalar Int/Bool V values are inline (Bool normalized to 0/1); Nothing is
control-flow only. Tagged kind/element-kind metadata is set at construction.

## 2. Allocation sites and owners

| Site | Size/kind | Owner after construction | Borrow rules | Error cleanup |
|---|---|---|---|---|
| `object_new` | `sizeof(SuruObject)` for collection | result caller-owned (refs=1) | borrowed by callee params; bridge retains on SURU path | checked_alloc overflow/OOM => runtime_error |
| `text_alloc_raw`/`text_new` | `sizeof(SuruObject)+len+1`, OBJ_TEXT | result caller-owned | Text values immutable; borrowed by read-only ops; insert/arg retained | checked_alloc fails before object visible |
| `suru_text_gather` | one Text block for sum lengths | caller-owned | list parts borrowed | overflow => runtime_error; parts validated kind; no validation of UTF-8 (documented) |
| `suru_text_read_file` | temp byte buffer then Text | caller-owned Text | path borrowed | temp freed on read/UTF-8 failure; runtime_error exits |
| `seq_grow` | `cap * sizeof(V)` | owned by collection; old freed after copy | collection internal | overflow guard; checked_alloc failure exits before swap |
| `map_reserve`/`map_rebuild` | entries/buckets arrays | owned by map | internal | growth overflow guards; checked_alloc failure exits |
| clone helpers | same as constructed target | returned to `suru_prepare_mutation` slot | source borrowed | old object released after slot swap on successful clone; failure exits |

0.14 guards: `seq_grow`, `map_rebuild`, `map_reserve` detect signed capacity
overflow; `checked_alloc` rejects `count * size` overflow and simulated
allocation failures.

## 3. Reference operations

- `suru_retain(o)`: null is no-op; checks dead refcount and refcount overflow;
  increments. `SURU_RUNTIME_DEBUG` additionally checks live-object registry.
- `suru_release(o)`: null no-op; checks dead refcount; decrements; at 0 frees
  children/arrays/object (Text inline block). Debug registry catches release
  of already-freed addresses before dereference.
- `v_retain`/`v_release`: dispatch only on reference kinds; scalar V ignored.
- Collections retain inserted reference elements/keys/values; replace/remove
  release replaced/removed references; COW clone retains all children.

## 4. Mutation/COW lifecycle

`list.append/replace/remove`, `map.insert/replace/remove`, `set.add/discard`
are preceded in IR by `collection.detach` (backend calls
`suru_prepare_mutation` on a slot). `suru_prepare_mutation` now validates:
non-null, collection kind (List/Map/Set; 0.14), refs==1 returns same object,
otherwise clones and releases old reference, updating the slot. The resulting
target is independently destructible and mutation preserves alias values.
Ownership verifier rejects mutation targets that are shared or have live
loaded temps unless detached.

## 5. Public entry validation and error behavior (0.14 additions)

Null/kind checks added for Text `length`, `byte_length`, `char_at_byte`,
`advance`, `char_code`, `at` reference, `read_text`, `gather` parts, join
non-text operands, `fail_with` message, `file_exists` (returns 0 for
non-Text); collection length/access already check kind/element/bounds;
`show_text` handles non-Text safely. All invalid conditions report via
`runtime_error` (stderr diagnostic, exit 1 unless a public API branch returns
a defined value such as file_exists 0).

## 6. Globals and shutdown

Globals are initialized by `global.init` in entry; runtime guard traps use
before init. Entry releases reference globals before return; generated
programs call `suru_runtime_shutdown` at process end, which checks live
allocation count (exits if `SURU_RUNTIME_LEAK_CHECK` is set) and clears the
initialized flag. Re-initialization after shutdown is tested. Debug registry
is independent and diagnostic only.

## 7. Audit findings/gaps

- 0.14 fixes missing Text-kind checks and mutation-prep collection check;
  overflow guards added for seq/map growth.
- Error paths using `runtime_error` terminate; OS reclaims on exit, while
  recoverable temporary buffers (`read_text`, `gather`) are freed before
  error exit.
- Remaining C/native assumptions: direct C API callers must pass valid
  objects; cyclic graphs via C API are unsupported; `gather` deliberately does
  not UTF-8 validate; equality has no cycle detector; C runtime/platform is
  not formally proven memory-safe.
- SURU runtime units remain behind the bridge/allowlist; no private layout
  access.
