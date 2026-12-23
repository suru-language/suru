# SURU Runtime ABI (0.12)

Status: complete (0.12). The public runtime ABI (`runtime/suru_runtime.h`)
is unchanged from 0.11.0: no symbol was renamed, removed, or given a new
signature. The interface version marker remains `SURU_RUNTIME_INTERFACE 0.5`.

## 1. Public symbols

There are 84 public `suru_*` functions declared in `runtime/suru_runtime.h`.
They are all present as exported text symbols in both the C-only reference
archive (`build/runtime/libsuru-runtime.a`) and the mixed archive
(`build/runtime/libsuru-runtime-mixed.a`). The full list, with category,
owner and ownership convention, is in `runtime-inventory-0.12.md` and is
machine-checked by `scripts/check-runtime-inventory.sh` and the ABI gate in
`scripts/build-suru-runtime.sh`.

Ownership summary (see `memory-ownership-0.12.md` for the bridge contract):

- Reference-returning constructors/accessors return an owned reference;
  the caller releases it once.
- Borrowed parameters are never consumed unless documented as a mutation
  (`suru_list_append_text`, `suru_map_insert`, etc. retain/consume as before).
- Scalar/void functions follow their existing contracts.

## 2. Internal symbol namespaces

| Prefix | Meaning | Archive visibility |
|---|---|---|
| `suru_*` (public list) | Stable public ABI | Both archives |
| `suru_ref_*` | C reference implementations of migrated public symbols | C-only archive (internal); named fallback targets in bridge |
| `suru_rt_*` | SURU-written implementations emitted by the SURU LLVM backend | Mixed archive only; internal dispatch targets |
| other `suru_*` internal helpers | Existing private helpers in `suru_runtime.c` / `runtime_platform.c` | Archive-internal; not public ABI |

The mixed archive exposes the same public `suru_*` symbol set as the C-only
archive when `suru_rt_*` and `suru_ref_*` are excluded. A `suru_rt_*` symbol
is never part of the public contract and is not documented for direct calls
by user code or by compiled programs; programs and C code call only the
public `suru_*` entry points.

## 3. Versioning policy

- The public interface version (`runtime/suru_runtime.h`) changes only when
  a public function is added, removed, or has an incompatible signature or
  semantic contract change.
- Adding an internal `suru_rt_*` or `suru_ref_*` helper does not change the
  public interface version.
- The C-only archive remains the reference for the public ABI; the mixed
  archive must pass the ABI equality gate against it before it is used.
- Migration of an existing public symbol from C reference to the SURU path
  does not change its public name or signature; it only changes which
  internal implementation services the call in the mixed archive.

## 4. Runtime ABI calls from generated code

Both the C backend (`compiler/src/backend/backend.c`) and the SURU-written
LLVM backend declare the same public `suru_*` symbols (`suru_text_of_int`,
`suru_text_of_bool`, `suru_text_join`, `suru_set_union`,
`suru_set_intersection`, `suru_set_difference`, etc.) and link against one
of the two runtime archives. They do not reference `suru_rt_*` directly and
remain agnostic to whether the linked archive routes a call to the C
reference body or to the SURU implementation.
