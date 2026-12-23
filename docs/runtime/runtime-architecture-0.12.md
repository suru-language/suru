# SURU Runtime Architecture (0.12)

Status: complete (0.12). The 0.12.0 milestone migrates a selected set of
high-level runtime behaviors from C into SURU source compiled by the
SURU-written LLVM backend, linked behind the unchanged public `suru_*` ABI
through thin C bridge wrappers. The C reference implementation remains
buildable and is the fallback and differential baseline.

## 1. Layers

```
program object (suru build / LLVM backend)
        │ calls the unchanged public suru_* ABI (runtime/suru_runtime.h)
        ▼
runtime_bridge.c  (thin C, compiled per mode)
   ├─ C-only mode (SURU_RUNTIME_C_ONLY): calls suru_ref_* directly
   └─ mixed mode (SURU_RUNTIME_USE_SURU): validates, retains borrowed
      reference inputs, dispatches to suru_rt_* for the migrated subset;
      null/mismatched/non-migrated cases fall back to suru_ref_*
        │                                  │
        ▼                                  ▼
suru_runtime.c (C reference core,    SURU runtime object (runtime/suru/*.suru
runtime_platform.c, runtime_internal.h) compiled by the SURU LLVM backend,
  suru_ref_* bodies, collections,     sentinel.call suru_* primitives only)
  ownership, process builtins,                │
  diagnostics                                  └─ suru_rt_text_of_int,
                                                  suru_rt_text_of_bool,
                                                  suru_rt_text_join,
                                                  suru_rt_set_{union,
                                                  intersection,difference}
                                                  _{int,bool,text}
```

- `runtime/runtime_platform.{c,h}` owns allocation accounting
  (`checked_alloc`/`checked_free`, `live_allocations`, `alloc_fail_after`),
  output, process/argument environment, `suru_runtime_init`/`shutdown`, file
  existence/read primitives, and error termination. The SURU runtime object
  never calls these directly; it uses only the public runtime primitives
  listed in `runtime-inventory-0.12.md`.
- `runtime/runtime_internal.h` declares the shared internal object kinds and
  structs used by the C core and the bridge; it is not part of the public
  interface.
- `runtime/runtime_bridge.c` is the only writer of the migrated public
  symbols. It is compiled without `SURU_RUNTIME_USE_SURU` into the C-only
  archive (`build/runtime/libsuru-runtime.a`) and with
  `SURU_RUNTIME_USE_SURU` into the mixed archive
  (`build/runtime/libsuru-runtime-mixed.a`).
- `runtime/suru/text.suru` and `runtime/suru/set_algebra.suru` hold the
  migrated implementations, listed in `runtime/suru/units.manifest`. They
  are functions only (no top-level statements, globals, I/O, recursion, or
  calls to migrated public symbols).
- The C reference implementation of each migrated function is renamed
  `suru_ref_<name>` and is never called through the public wrapper from
  inside the runtime.

## 2. Archives

| Archive | Producer | Composition | Purpose |
|---|---|---|---|
| `build/runtime/libsuru-runtime.a` | CMake target `suru-runtime` | `suru_runtime.o`, `runtime_platform.o`, `runtime_bridge.o` (C-only mode) | C reference runtime; default fallback; differential baseline |
| `build/runtime/libsuru-runtime-mixed.a` | `scripts/build-suru-runtime.sh` | LLVM-emitted SURU runtime object + the same C core/platform objects + bridge compiled with `SURU_RUNTIME_USE_SURU` | Normal runtime archive once built; exercises SURU implementations |

The public defined-symbol set (all `T` symbols starting `suru_`, excluding
internal `suru_rt_*` and `suru_ref_*`) must be identical in both archives.
`scripts/build-suru-runtime.sh` enforces this gate and also fails if the
emitted library defines `main`/`_suru_entry` or the SURU object has undefined
symbols outside the documented primitive set.

## 3. Selection

`compiler/src/main.c` resolves the runtime archive used by `suru build` and
`suru sir-build` in this order:

1. `SURU_RUNTIME_ARCHIVE` environment variable, when set (explicit override;
   scripts building the driver or mixed archive pin this to the C-only
   archive to avoid a bootstrap cycle).
2. The compiled-in mixed archive path
   (`SURU_RUNTIME_MIXED_ARCHIVE`, default
   `<build>/runtime/libsuru-runtime-mixed.a`) when it exists and is readable.
3. The compiled-in C-only reference archive (`SURU_RUNTIME_ARCHIVE` macro,
   default `<build>/runtime/libsuru-runtime.a`).

Because the mixed archive is produced by a driver that was itself linked
against the C-only archive, and the runtime units are emitted with
`--emit=llvm-lib` (declared functions only, no entry point), there is no
bootstrap cycle. The C-only archive remains buildable at all times, so the
compiler works with or without the mixed archive present.

## 4. Non-claims

0.12 does not make SURU fully self-hosted or C-free: the C bootstrap
compiler, C reference backend (`suru sir-build`), LLVM 21 tools, host linker,
and the C runtime core/platform remain dependencies. Only the documented
migrated subset runs as SURU-written code in the mixed archive; everything
else stays in the C reference path.
