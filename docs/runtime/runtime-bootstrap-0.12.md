# SURU Runtime Bootstrap (0.12)

Status: complete (0.12). This document records how the mixed runtime archive
is produced without a bootstrap cycle, and how the compiler selects it.

## 1. Build graph

```
runtime/suru/units.manifest  (text.suru, set_algebra.suru)
        │  deterministic validation + concatenation + reproducibility cmp
        ▼
runtime.suru (combined runtime units; functions only)
        │  driver --emit=llvm-lib -O0
        ▼
runtime.ll ── opt -passes=verify ── llc -relocation-model=pic -filetype=obj
        │                                       │
        │                                       ▼
        │                              runtime_suru.o  (suru_rt_*)
        │
C reference objects (suru_runtime.c, runtime_platform.c, runtime_bridge.c)
compiled with -DSURU_RUNTIME_USE_SURU
        │
        ▼
ar rcsD libsuru-runtime-mixed.a  (atomic temp + rename)
```

The `driver` used to emit `runtime.ll` is built by
`scripts/build-suru-runtime.sh` from `compiler/selfhost/units.driver.manifest`
via `scripts/build-selfhost.sh` with `SURU_RUNTIME_ARCHIVE=<C-only archive>`
explicitly set. Therefore the driver never depends on the mixed archive,
which is the artifact it helps produce. The C-only archive itself is built
by CMake from `runtime/{suru_runtime,runtime_platform,runtime_bridge}.c`
without `SURU_RUNTIME_USE_SURU`, so it is always available.

## 2. Build script gates

`scripts/build-suru-runtime.sh`:

- rejects manifest path traversal, missing units, and duplicate entries;
- concatenates deterministically and checks a second concatenation is
  byte-identical;
- runs driver `--emit=llvm-lib` on the combined units and fails unless the
  emitted `.ll` has no `main` definition and no `_suru_entry` reference;
- runs `opt -passes=verify` on the emitted `.ll` and `llc
  -relocation-model=pic -filetype=obj` to produce `runtime_suru.o`;
- verifies all 15 expected `suru_rt_*` symbols exist in the object;
- verifies all undefined symbols in the SURU object are documented runtime
  primitives (no call back into a migrated public wrapper);
- compiles the C layer objects with `-DSURU_RUNTIME_USE_SURU` and archives
  them with the SURU object atomically;
- checks the public defined `suru_*` symbol set (excluding `suru_rt_*` and
  `suru_ref_*`) is identical to the C-only reference archive;
- supports `--ll`, `--out`, `-O0`/`-O1`, `--c-only`, `--sanitize-c`, and
  `LLVM_DRIVER`, `SURU_BIN`, `OPT`, `LLC`, `CC`, `AR`,
  `SURU_RUNTIME_ARCHIVE`, `SURU_RUNTIME_MIXED_OUT` overrides.

Successful output example:

```
build-suru-runtime: build/runtime/libsuru-runtime-mixed.a (15 SURU symbols, 90 public suru_* symbols)
```

## 3. Compiler archive selection

`compiler/src/main.c` resolves the runtime archive per `suru build` /
`suru sir-build` invocation:

1. `SURU_RUNTIME_ARCHIVE` environment variable if set;
2. else the compiled-in mixed archive path
   (`SURU_RUNTIME_MIXED_ARCHIVE`, `<build>/runtime/libsuru-runtime-mixed.a`)
   if it exists and is readable;
3. else the compiled-in C-only archive path (`SURU_RUNTIME_ARCHIVE` macro,
   `<build>/runtime/libsuru-runtime.a`).

`scripts/build-selfhost.sh` pins `SURU_RUNTIME_ARCHIVE` to the C-only archive
unless the caller already set it, so selfhost/bootstrap drivers always link
the C-only runtime. Existing failure behavior is preserved: when none exists,
the compiler reports its archive-not-found diagnostic.

## 4. Verification

- `scripts/check-runtime-differential.sh` builds a C-only-linked driver,
  builds the mixed archive in a temp dir, and exercises programs linked
  against both archives (C backend and LLVM backend paths), the value test,
  a sanitized C layer variant with the SURU object, and a direct bootstrap
  link of an emitted SURU object + C bridge/platform/core objects.
- CTest `runtime_differential` runs that harness; `runtime_inventory`
  checks the inventory document and archive symbols; `runtime_memory` and
  `runtime_values` run the sanitized value tests.
- The C-only archive can always be forced for any test using
  `SURU_RUNTIME_ARCHIVE`.
