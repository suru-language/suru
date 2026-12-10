# SURU

SURU is an original general-purpose programming language under incremental
development. This repository contains the C bootstrap compiler targeting
SURU 0.1.0.

## Current status

Milestone 0 provides the build foundation, an isolated LLVM C API adapter, and
a real `suru version` command. It does **not** yet read or compile `.suru`
files. The lexer, parser, semantic analysis, SURU IR, native code generation,
runtime, and the `check`, `build`, and `run` commands remain unimplemented.

## Development environment

The initial platform is Linux x86-64. The development tools used for this
milestone are:

| Dependency | Version |
| --- | --- |
| GCC | 15.2.0 |
| Clang | 21.1.8 |
| CMake / CTest | 4.2.3 |
| Ninja | 1.13.2 |
| LLVM development package | **21.1.8 (exactly required)** |
| GNU ld | 2.46 |

CMake 3.20 or newer and another standards-compliant C11 compiler may be used,
but LLVM must be exactly 21.1.8. No Python installation or third-party test
framework is required.

## Build and test

On the documented Ubuntu/LLVM installation:

```sh
cmake -S . -B build -G Ninja \
  -DCMAKE_BUILD_TYPE=Debug \
  -DLLVM_DIR=/usr/lib/llvm-21/lib/cmake/llvm
cmake --build build
ctest --test-dir build --output-on-failure
```

For a different LLVM 21.1.8 installation, point `LLVM_DIR` at the directory
containing its `LLVMConfig.cmake`. Configuration intentionally fails for a
missing or different LLVM version. See [the build guide](docs/compiler/build.md)
for clean builds and troubleshooting.

A sanitizer build:

```sh
cmake -B build-asan -DSU_SANITIZE=ON
cmake --build build-asan
ctest --test-dir build-asan
```

## Command line

```sh
./build/compiler/suru version
```

Expected output:

```text
SURU 0.1.0
LLVM backend 21.1.8
```

Exit codes are 0 for success, 1 for backend initialization failure, and 2 for
invalid command-line usage. All other commands currently return exit code 2.

## Repository map

- `compiler/` — C bootstrap sources and public compiler interfaces.
- `tests/` — native unit tests and CTest CLI behavior tests.
- `bootstrap/stage0/c-bootstrap/` — stage-0 ownership and dependency ledger.
- `docs/architecture/` — compiler pipeline and component boundaries.
- `docs/compiler/` — reproducible build instructions.
- `docs/decisions/` — accepted architectural decisions.

Future source, runtime, standard-library, and tooling directories will be added
with their implementations rather than as empty placeholders.

## Language features (planned)

Functions (first-class, higher-order, returning), **generics** (type-erased
`func f<T>`), records (positional and named-field construction), arrays and
strings (indexing, iteration, slicing, split/join), enums, compile-time
`const` expressions, closures with capture-by-value, `use` module includes,
and a CLI with program arguments. Operators cover arithmetic (with mixed
int/float promotion), comparison, logical, bitwise/shift, and a ternary
conditional.

## Highlights (planned)

- **Original implementation.** Lexer, parser, semantic engine, bytecode,
  verifier, VM, and runtime written from scratch.
- **Memory safe.** No raw pointers in the language; bounds-checked arrays;
  overflow-safe arithmetic; a custom tracing GC.
- **Verified bytecode.** The VM refuses to run a module that has not passed the
  bytecode verifier.
- **Portable.** The bytecode format is architecture-independent; Linux
  x86-64 is the bootstrapped target.

## License

SURU is available under the [MIT License](LICENSE).
