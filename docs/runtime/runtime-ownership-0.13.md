# Runtime Ownership (0.13)

Status: complete (0.13). Ownership rules are unchanged from 0.12; this
document records them and the new 0.13 call paths.

## 1. Model

`SuruObject` values (Text, List, Set, Map) are reference counted. Construction
and accessors that return references return caller-owned references; inputs
to bridge-wrapped value functions are borrowed and not consumed. Mutation
functions retain inserted values (consume-retain). COW detachment is performed
by C `suru_prepare_mutation` / `refs != 1` checks (D5).

## 2. SURU call boundary

Compiled SURU functions auto-release reference parameters at exit and return
an owned reference for reference-typed results. Therefore `runtime_bridge.c`
retains each borrowed reference input exactly once immediately before calling
`suru_rt_*`. C fallback calls `suru_ref_*` with original arguments and retains
nothing, because the C reference functions borrow their inputs and return
owned results independently.

| Public call | SURU target | Bridge retains | Returned value |
|---|---|---|---|
| `suru_text_at(t, index, file, line)` | `suru_rt_text_at(t, index)` | `t` only when prevalidation succeeds | new one-code-point Text owned by caller |
| `suru_set_sorted(set)` | `suru_rt_set_sorted_{int,bool}(set)` | `set` only for Int/Bool dispatch | new List owned by caller |

Invalid cases never retain before fallback. On the SURU path the callee's
auto-release balances the bridge retain; the returned reference remains owned
by the caller (no extra retain after the call).

## 3. New 0.13 paths

### `suru_text_at`

- Bridge checks non-null Text, nonnegative index, valid UTF-8 through the
  target, and in-range index. If valid: `suru_retain(t)`, call
  `suru_rt_text_at(t, index)`.
- SURU iterates with `repeat each c in t`. Each iteration's one-code-point
  Text is owned by the loop variable; on `give c` the IDENT load retains it,
  then all scopes/parameters are released, leaving the returned Text with one
  ownership. The loop stops at the target; the snapshot and loop variable are
  released on return.
- If any validation fails, no retain is taken and `suru_ref_text_at` emits
  the exact C diagnostic and exits (or returns NULL after error).

### `suru_set_sorted`

- Bridge validates non-null Set and Int/Bool element kind; retains the set;
  dispatches to the typed SURU function.
- Int implementation creates a local `List of Int`, copies elements with
  `append`, insertion-sorts with `at`/`replace`, and returns the list. Each
  `replace` uses a local unique list, so `collection.detach` sees refs == 1
  and no copy is made. The input set is only read via `repeat each`.
- Bool implementation creates a local `List of Bool` and two read passes over
  the set append false elements then true elements; sets contain unique
  values so the result is sorted.
- Source set is retained by the bridge and released by the callee; source
  remains alive for the caller and is never mutated. Result List is owned by
  the caller; scalar elements need no child retain.

## 4. Fallback and deferred paths

`suru_text_gather`, `suru_map_sorted_keys`, Text/unsupported sorted views,
and all equality/collection/platform functions remain C reference; their
ownership rules are unchanged and documented in `runtime-migration-0.13.md`
and `runtime-inventory-0.13.md`.

Leaks are checked by `test_runtime_values` (`expect_live(0)` before shutdown),
`SURU_RUNTIME_LEAK_CHECK=1`, sanitized C layers, and the differential
harness. Since 0.13, Text bytes are stored inline after the `SuruObject`
header, so `suru_release` frees one block for a Text; this does not change
public ownership rules.
