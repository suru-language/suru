# Decision: Use llvm-config instead of find_package(LLVM) for LLVM 21

Date: 2026-12-10
Status: Accepted

## Context

The bootstrap compiler links LLVM 21 (pinned development version) through the
C API (`llvm-c`). On this development system, `find_package(LLVM 21 CONFIG)`
fails because LLVM's exported CMake targets (`LLVMSupport`, etc.) reference
`zstd::libzstd_shared`, and the zstd development package (which provides that
CMake target) is not installed.

## Decision

Use `llvm-config-21` directly:

- include directory from `--includedir`
- library directory from `--libdir`
- link flags from `--libs` and `--system-libs`
- version check enforced by the build (`^21`)

This links the monolithic `libLLVM-21` shared library, which already carries
the zstd dependency, avoiding the unresolvable CMake target.

## Consequences

- No `find_package(LLVM)` in the build; llvm-config must be on PATH.
- LLVM usage remains isolated to `compiler/src/backend/backend.c`, so this
  decision affects only build wiring, not compiler architecture.
- If a future system provides the full LLVM CMake package, this decision can
  be revisited.
