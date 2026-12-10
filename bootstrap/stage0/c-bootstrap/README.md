# Stage 0: C bootstrap

The current bootstrap implementation is under `compiler/`, not duplicated in
this directory. This record identifies the temporary C-owned components and
tracks dependencies that later SURU-native stages must reduce or replace.

## C-owned bootstrap components

| Component | Current source | Migration status |
| --- | --- | --- |
| CLI | `compiler/src/main.c` | Temporary C implementation |
| Backend-facing interface | `compiler/include/suru/backend.h` | C11 API; SURU-owned semantics |
| LLVM adapter | `compiler/src/backend/llvm/backend_llvm.c` | Temporary C implementation |
| Version constants | `compiler/include/suru/version.h` | Temporary C header |
| Unit assertion harness | `tests/unit/` | Temporary C test support |

There is no SURU runtime or standard-library implementation in Milestone 0, so
no corresponding C dependency is claimed for them yet.

## External dependencies tracked separately

| Dependency | Development version | Purpose |
| --- | --- | --- |
| C11 compiler and C headers | GCC 15.2.0; Clang 21.1.8 available | Build the bootstrap |
| CMake / CTest | 4.2.3; project minimum CMake 3.20 | Configure and test |
| Ninja | 1.13.2 | Execute the generated build |
| LLVM | 21.1.8 exactly | Initial backend adapter |
| GNU ld | 2.46 | Native platform linker; later executable linking |
| Linux x86-64 and system C library | Host-provided | Process, output, and platform services |

LLVM, the operating system, and the native linker are external platform/backend
dependencies rather than C-language semantics. Their interfaces must remain
behind stable abstractions as the compiler migrates to SURU.

Python is not required by the compiler, build, runtime, or tests. No SURU source
is compiled by the current stage-0 executable.
