# Compiler and Runtime Dependencies (0.13)

Status: complete (0.13). 0.13 keeps the 0.12 dependency and build model with
no new external dependency.

## 1. External tools

| Dependency | Version/role |
|---|---|
| C11 compiler (`cc`, `clang-21` available) | C bootstrap compiler, C test programs, C reference runtime; `-Wall -Wextra -Wpedantic` warning-free |
| CMake + Ninja | builds compiler, runtime, tests |
| LLVM 21 (`llvm-config-21`, `opt`, `llc`) | backend object code; LLVM headers confined to `compiler/src/backend/backend.c`; selfhost LLVM emitter emits text IR consumed by LLVM tools |
| POSIX/libc | host platform, file/process primitives in `runtime_platform.c` |
| `nm`, `ar`, `cmp`, `sort`, `awk`, `sh`, `gprof`, `/usr/bin/time` | archive gates, harness scripts, profiling/benchmark (gprof only; `perf` unavailable on development host) |

## 2. Build sources (0.13)

- C compiler/backend/runtime: `compiler/src/**`, `compiler/include/suru/*.h`,
  `runtime/runtime_platform.{c,h}`, `runtime/suru_runtime.c`,
  `runtime/runtime_bridge.c`, `runtime/runtime_internal.h`,
  `runtime/suru_runtime.h`.
- Self-hosted compiler stages: `compiler/selfhost/**` manifest units
  (`units.driver.manifest`), emitted by the syntax front end without a C
  front end for SURU source.
- SURU runtime units: `runtime/suru/units.manifest`:
  `runtime/suru/text.suru`, `runtime/suru/set_algebra.suru`. Functions only;
  18 `suru_rt_*` symbols in the mixed archive.
- Tests/fixtures: `tests/runtime/**`, `tests/selfhost/**`,
  `tests/programs/**`, harnesses under `scripts/`.

## 3. Runtime layering dependencies

`program -> public suru_* ABI -> runtime_bridge.c -> suru_rt_* (SURU object,
mixed only) or suru_ref_* (C reference)`. The bridge depends on private layout
via `runtime_internal.h` only for validation and on documented public C
primitives (`build-suru-runtime.sh` undefined-symbol gate). The SURU runtime
object depends only on those primitives; C-only archive has no SURU runtime
object and is used to build the self-hosted driver, avoiding a bootstrap
cycle.

## 4. Not claimed

No C-free, LLVM-free, or fully self-hosted status; C reference runtime and
C bootstrap remain. No change to SIR 1 format or external interface 0.5.
