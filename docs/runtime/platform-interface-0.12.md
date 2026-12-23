# SURU Runtime Platform Interface (0.12)

Status: complete (0.12). The platform layer (`runtime/runtime_platform.h`,
`runtime/runtime_platform.c`) was split out of the monolithic runtime in
0.12 without changing the public API. It isolates OS/allocation concerns from
language-value semantics, so the SURU-written runtime units can be linked
against a small, documented set of runtime primitives.

## 1. Responsibilities

- **Allocation accounting and failure injection:** `checked_alloc`,
  `checked_free`, `live_allocations`, `alloc_fail_after`, leak reporting at
  shutdown, and the `SURU_RUNTIME_LEAK_CHECK=1` exit-status behavior.
- **Process and environment:** `suru_runtime_init`, `suru_runtime_shutdown`,
  `suru_runtime_set_args`, `suru_args_count`, `suru_arg_text`,
  `suru_fail_with`, and argument storage used by generated entry code.
- **Output:** `suru_show_*` primitives and output flushing; runtime error
  termination with `file:line` diagnostics.
- **File primitives:** `suru_file_exists`, `suru_text_read_file`.
- **Runtime error helpers:** consistent `runtime_error` exit diagnostics used
  by the C reference functions (out-of-range, missing key, type mismatch,
  zero divisor, etc.).

## 2. Boundary with SURU runtime units

The SURU units under `runtime/suru/` do not call platform functions directly
(they have no access to C headers or platform state). Their lowered LLVM
object may call only public runtime primitives that are explicitly allowed
by `scripts/build-suru-runtime.sh` and listed in `runtime-inventory-0.12.md`.
At present those are:

- reference ownership: `suru_retain`, `suru_release`;
- Text: `suru_text_from_cstr`, `suru_text_gather`;
- List of Text: `suru_list_length`, `suru_list_text`, `suru_list_at_text`;
  plus the list/map/set primitives needed for local collection construction
  actually emitted by the backend;
- Set access and construction used by the typed set algebra:
  `suru_set_empty`, `suru_set_length`, `suru_set_at_*`, `suru_set_add_*`,
  `suru_set_contains_*`.

Any new undefined symbol in the SURU runtime object is a build failure until
it is documented in the allowlist; this prevents silent growth of the
primitive surface.

## 3. Platform portability notes

- The C layer is strict C11 with `_POSIX_C_SOURCE=200809L` for checked
  allocation/leak reporting and uses `malloc`/`free` through checked wrappers.
  Warning-free under `-Wall -Wextra -Wpedantic`.
- `suru_file_exists` and `suru_fail_with` use the existing POSIX host
  interface; no new OS dependency was introduced in 0.12.
- The runtime remains single-threaded and deterministic; no threads, locks,
  or global constructors are added by migration.
