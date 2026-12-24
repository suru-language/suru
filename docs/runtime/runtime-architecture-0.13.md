# SURU Runtime Architecture (0.13)

Status: complete (0.13). 0.13 keeps the 0.12 layered runtime and expands the
SURU-written subset with code-point Text access and Int/Bool sorted set views.

## 1. Layers

```
program object (suru build / LLVM backend)
        │ unchanged public suru_* ABI (runtime/suru_runtime.h, 84 symbols)
        ▼
runtime_bridge.c (thin C, compiled per archive)
   ├─ C-only: calls suru_ref_* / C reference directly
   └─ mixed (SURU_RUNTIME_USE_SURU): validate, retain borrowed refs, call
      suru_rt_* for migrated subset; fallback to suru_ref_* on unsupported,
      invalid, or deferred inputs
        │                                  │
        ▼                                  ▼
suru_runtime.c (C reference core,    SURU runtime object (runtime/suru/*.suru
runtime_platform.c, runtime_internal.h     compiled by --emit=llvm-lib via the
  suru_ref_* bodies, collections,          SURU LLVM backend), only public
  ownership, process builtins,             C primitives:
  diagnostics)                             - suru_rt_text_of_int/_of_bool/_join
                                           - suru_rt_text_at
                                           - suru_rt_set_{union,intersection,
                                             difference}_{int,bool,text}
                                           - suru_rt_set_sorted_{int,bool}
```

- `runtime_platform.c` owns allocation accounting, simulated failure, output,
  argv/environment, file existence/read, init/shutdown, diagnostics.
- `runtime_internal.h` holds private object layout and `suru_ref_*` prototypes;
  used only by C core/bridge, never by SURU units.
- `runtime_bridge.c` is the only writer of migrated public symbols and the
  only caller of `suru_rt_*`.
- `runtime/suru/text.suru` and `runtime/suru/set_algebra.suru` are functions
  only (no globals/top-level statements/modules/I/O/`fail_with`/recursion/
  calls to migrated public names), listed in `runtime/suru/units.manifest`.

## 2. Archives and selection

| Archive | Composition | Purpose |
|---|---|---|
| `build/runtime/libsuru-runtime.a` | C runtime + platform + bridge (C-only mode) | bootstrap-safe reference, differential baseline |
| `build/runtime/libsuru-runtime-mixed.a` | emitted SURU runtime object + C layers with `-DSURU_RUNTIME_USE_SURU` | runtime with SURU dispatch |

`scripts/build-suru-runtime.sh` builds the mixed archive from deterministic
manifest concatenation through `--emit=llvm-lib`, `opt -passes=verify`, `llc`,
C layer compilation, and `ar rcsD`; it enforces no main/entry, 18 expected
`suru_rt_*` symbols, allowlisted undefined primitives, and public ABI
equality (84 public `suru_*` excluding `suru_rt_*` and `suru_ref_*`).

`compiler/src/main.c` selection order is unchanged: explicit
`SURU_RUNTIME_ARCHIVE`; else compiled-in mixed path when readable; else
C-only. Selfhost/bootstrap scripts pin the C-only archive.

## 3. 0.13 additions

- `suru_text_at`: bridge prevalidates success domain (including lazy UTF-8
  through target only), retains input, dispatches to `suru_rt_text_at`;
  errors fall back to `suru_ref_text_at` with original file/line.
- `suru_set_sorted`: bridge dispatches Int/Bool element kinds to SURU
  insertion/selection sorted views; Text and nested/unsupported kinds fall
  back to C `suru_ref_set_sorted` to preserve byte order and qsort edge
  behavior.
- `suru_text_gather`, `suru_map_sorted_keys`, and structural equality remain
  C reference (documented reasons in `runtime-migration-0.13.md`).

## 4. Non-claims

0.13 is not full self-hosting and not C-free: C bootstrap compiler, C
reference backend, LLVM 21 tools, host linker, and C runtime core/platform
remain dependencies. Only the documented migrated subset runs as
SURU-written code in the mixed archive; deferred operations stay in C.
