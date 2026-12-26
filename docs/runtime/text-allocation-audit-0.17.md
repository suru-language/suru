# Text Allocation Audit - Version 0.17

Status: implemented slice. Records the allocation-free evidence for bounded
Text and the classification of what is outside the guarantee.

## What is audited

1. **Bounded runtime archive heap audit** (`check-bounded-memory.sh` section
   5): `nm -u build/runtime/libsuru-bounded-runtime.a` has no undefined
   `malloc`/`calloc`/`realloc`/`free`.
2. **Strict binaries legacy-symbol audit** (section 14 for Text, sections
   1/6/10/11 for Int/Bool/globals): `nm` of each bounded executable contains
   no `suru_runtime_*`, `suru_text_*`, `suru_list_*`, `suru_retain`,
   `suru_release` legacy symbols (only `suru_bounded_*` bounded runtime
   symbols).
3. **Allocation wrappers at runtime**: every bounded Text program is built
   with `SURU_BOUNDED_WRAP_ALLOC=1` and run; both backends also link
   `-Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc,--wrap=free` and run the
   success and failure (`text_index_bad`) paths. No guarded allocation event
   occurs.
4. **Static literal dedup / determinism**: `text_literal.ll` has a single
   `@.str` constant for the repeated literal `"a"`; two SURU emits are
   byte-identical.
5. **Verifier OOM fail-closed** (not runtime allocation): injected failures
   at C points 0..12 on `text_join_chain.suru` and SURU `SURU_VERIFIER_MODE=1`
   at point 0 report `verification-oom` (or `ownership-verification-oom`)
   with non-zero exit and no output.

## What was migrated / added

- New non-public symbols in `runtime/bounded/bounded_text.c`:
  `suru_bounded_text_try_{validate,len,byte_len,at,char_at_byte,advance,equal,
  join,of_int,of_bool}`, strict `suru_bounded_text_*` wrappers, and
  `suru_bounded_show_text` in `runtime/platform/process_boundary.c`.
- New bounded errors 14..18 in `runtime/bounded/bounded_runtime.h`.
- No legacy public API (84 symbols) change; `runtime/suru_runtime.c` and
  `runtime/runtime_bridge.c` untouched by bounded Text.

## Outside the guarantee (classified)

- Process startup (libc CRT, dynamic loader), compiler host execution, the C
  platform/bootstrap toolchain, and LLVM emission are outside the bounded
  allocation-free guarantee.
- The bounded runtime's own tiny runtime init/guard bookkeeping
  (`suru_bounded_runtime_init/shutdown`, `suru_bounded_alloc_guard_*`) is
  linked into strict binaries and is not heap-allocating; allocator wrappers
  confirm no guarded allocation during execution.
- Legacy (non-bounded) Text path remains reference-counted/COW and is
  intentionally not allocation-free.

## Evidence commands

```
nm -u build/runtime/libsuru-bounded-runtime.a | grep -E ' U (malloc|calloc|realloc|free)$'
nm <bounded binary> | grep -E 'suru_runtime_|suru_text_|suru_list_|suru_retain$|suru_release$'
ctest --test-dir build -R 'bounded' --output-on-failure
```
(`bounded_runtime` 124 checks; `bounded_programs` runs all sections including
the Text audit and parity.)

## Caveats

The nm/wrapper evidence covers the bounded Text subset actually implemented
(literals, local bindings, `length`/`at`/iteration/show/equality/`join`/
`text_of`, immutable literal globals) and the tested failure paths. It is not
a proof for unsupported operations (rejected before emission). The SURU
backend emits one extra unused static descriptor for the diagnostic source
filename; it is a module constant and does not allocate at runtime. The
robustness of the C/SURU verifiers under adversarial allocation failure is
covered only by the injected points in the harness.
