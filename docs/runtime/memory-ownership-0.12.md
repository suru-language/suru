# SURU Runtime Memory and Ownership (0.12)

Status: complete (0.12). The reference-counting object model is unchanged.
This document records the bridge contract that keeps it intact when a public
runtime call is routed to a SURU-written implementation.

## 1. Reference-counting invariants (unchanged)

- Every `SuruObject` has a refcount; `suru_retain` increments and
  `suru_release` decrements and destroys at zero.
- Constructors and accessors that return a reference return an owned
  reference (refcount already held for the caller).
- `SURU_RUNTIME_LEAK_CHECK=1` reports unfreed allocations at shutdown and
  changes the exit status when leaks remain.

## 2. Bridge ownership contract

When a public function is routed through `runtime/runtime_bridge.c` in the
mixed archive (`SURU_RUNTIME_USE_SURU`):

1. **Validation and fallback first.** The wrapper verifies arguments (null,
   wrong kind, mismatched element kinds, non-migrated element kinds). If the
   call is not eligible for the SURU path, it calls the C reference
   `suru_ref_*` with the original arguments, without retaining anything.
   This preserves exact fallback behavior and diagnostics.
2. **Retain borrowed reference inputs on the SURU path only.** Reference
   parameters are auto-released by compiled SURU callees at function exit.
   Before calling a `suru_rt_*` function, the wrapper calls `suru_retain`
   on each borrowed reference argument it passes; the callee's auto-release
   balances that retain. The wrapper never retains on fallback paths.
3. **Return an owned result.** The SURU callee returns an owned reference
   to the wrapper; the wrapper passes it through as the caller-owned result.
   No extra retain is performed on the result.
4. **No recursion through the public ABI.** SURU runtime implementations use
   only runtime primitives (`suru_retain`, `suru_release`,
   `suru_text_from_cstr`, `suru_text_gather`, set/list primitives, etc.)
   and never call a migrated public symbol (`suru_text_of_int`,
   `suru_set_union`, ...). This avoids wrapper -> SURU -> wrapper cycles.
5. **Error and failure paths.** Validation failures and allocation failures
   unwind through the C reference path; wrappers do not leak retains on
   paths that never enter the SURU callee.

Concretely:

- `suru_text_of_int(value)` and `suru_text_of_bool(value)` take scalars and
  dispatch directly to `suru_rt_text_of_int`/`suru_rt_text_of_bool`.
- `suru_text_join(a, b)`: if either argument is null, fall back to
  `suru_ref_text_join`; otherwise retain `a` and `b`, call
  `suru_rt_text_join(a, b)`, and return the owned result.
- `suru_set_union`/`intersection`/`difference(a, b)`: if either is null, not
  a set, or the sets have mismatched or non-Int/Bool/Text element kinds,
  fall back to the matching `suru_ref_set_*`; otherwise retain both
  operands, dispatch to the typed `suru_rt_set_*_{int,bool,text}`, and
  return the owned result. Operands are never mutated and remain owned by
  the caller.

## 3. Leak accounting evidence

- `tests/runtime/test_runtime_values.c` runs the same retained/released
  cases and error paths against both archives with
  `SURU_RUNTIME_LEAK_CHECK=1`; expected live-allocation count is 0 after
  each group and at shutdown.
- `scripts/check-runtime-differential.sh` builds the value test and a
  sanitized variant of the C layers with the SURU runtime object under
  ASan+UBSan and leak detection; it also links and runs programs with
  programs' runtime errors normalized for comparison.
- `tests/runtime/test_runtime_memory.c` (existing 556-check suite) still
  passes against the layered C sources and exercises collection ownership,
  COW, and allocator-failure injection.
- These sanitizer/leak runs are evidence, not a formal memory-safety proof.
