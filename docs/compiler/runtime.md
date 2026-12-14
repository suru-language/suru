# SURU Runtime

The runtime is a C library (`runtime/`) linked into every compiled program.
Its interface (`runtime/suru_runtime.h`) contains no LLVM types.

## Value model (0.5)

- `Int`/`Bool` are immediate; `Text`, `List`, `Map`, `Set` are reference-counted
  `SuruObject` values.
- One object header carries refcount and object kind. Lists/sets store tagged
  `SuruValue` items; maps store tagged key/value entries; Text stores UTF-8
  bytes, byte length, and a cached hash.
- Containers own their reference children: construction/COW clone retains,
  destruction releases. Stored values are immutable via copy-on-write.

## Memory strategy

Reference counting with copy-on-write. `suru_prepare_mutation(&slot)` clones
when shared. Reclamation is deterministic at scope/loop/return boundaries.
Nested types are finite and non-recursive, so cycles cannot exist and no
tracing collector is required. Allocation failure/overflow are defined
runtime errors.

## API (0.5 highlights)

- Lifecycle: `suru_runtime_init/shutdown`, `suru_runtime_live_allocations`,
  test-only `suru_test_alloc_fail_after`.
- Ownership: `suru_retain`, `suru_release`, `suru_prepare_mutation`.
- Text: `suru_text_from_cstr`, `suru_text_join`, `suru_text_of_int/bool`,
  `suru_text_length` (code points).
- Lists: `suru_list_int/bool/text/ref_kind`, `suru_list_at_*`,
  `suru_list_append_*`, `suru_list_replace_*`, `suru_list_remove`,
  `suru_list_length`.
- Sets: `suru_set_empty`, `suru_set_add_*`, `suru_set_discard_*`,
  `suru_set_contains_*`, `suru_set_at_*`, `suru_set_length`.
- Set algebra (0.6): `suru_set_union/intersection/difference` (new set;
  operands unchanged).
- Text access/construction (0.6): `suru_text_at` (one code point, checked),
  `suru_text_gather` (List of Text, one allocation), `suru_text_read_file`
  (UTF-8 validated).
- Sorted views (0.6): `suru_set_sorted`, `suru_map_sorted_keys`.
- Maps: `suru_map_empty`, `suru_map_contains/get/insert/replace/remove`,
  `suru_map_key_at`, `suru_map_length`; keys/values pass a scalar and a
  pointer slot; reference kinds use the pointer.
- Equality: `suru_equal_int/bool/ref` (structural for references).
- Display: `suru_show_int/bool/text/list/set/map` (nested inline).

## Errors

Diagnostics name the operation (with `file:line` when available) and exit
nonzero for invalid index, missing/duplicate map keys, type mismatch, mutation
of shared storage without detach (internal invariant), and allocation failure.
