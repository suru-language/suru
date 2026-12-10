# Building the SURU bootstrap compiler

## Supported development setup

Milestone 0 targets Linux x86-64 and requires an exact LLVM 21.1.8 development
installation. The observed development environment is:

- GCC 15.2.0 (`cc`) and Clang 21.1.8;
- CMake/CTest 4.2.3 (project minimum: CMake 3.20);
- Ninja 1.13.2;
- LLVM headers, libraries, `llvm-config-21`, and CMake package files 21.1.8;
- GNU ld 2.46.

The compiler uses the LLVM C API and CMake's exported LLVM package. Python is
not part of the build, compiler, test runner, or runtime.

## Configure, build, and test

From the repository root:

```sh
cmake -S . -B build -G Ninja \
  -DCMAKE_BUILD_TYPE=Debug \
  -DLLVM_DIR=/usr/lib/llvm-21/lib/cmake/llvm
cmake --build build
ctest --test-dir build --output-on-failure
./build/compiler/suru version
```

`LLVM_DIR` must name the directory containing `LLVMConfig.cmake`, not the LLVM
installation prefix or a library file. The path above is the documented host
path; substitute the equivalent path for another LLVM 21.1.8 installation.
CTest is enabled by default through `BUILD_TESTING`.

To prove that generated state is not masking a defect, configure a separate
fresh tree instead of reusing `build/`:

```sh
cmake -S . -B build-clean -G Ninja \
  -DCMAKE_BUILD_TYPE=Debug \
  -DLLVM_DIR=/usr/lib/llvm-21/lib/cmake/llvm
cmake --build build-clean
ctest --test-dir build-clean --output-on-failure
```

Both `build/` and `build-*` directories are ignored by Git.

## Configuration failures

- **LLVM not found:** install or locate the LLVM 21.1.8 development package and
  set `LLVM_DIR` to its CMake package directory.
- **Wrong LLVM version:** the project intentionally rejects versions other than
  21.1.8. Do not bypass this by selecting an unversioned `llvm-config` or editing
  generated cache entries. An LLVM upgrade requires a deliberate project change
  and revalidation.
- **Compiler does not support C11:** select a C11-capable compiler before
  configuring, for example through the `CC` environment variable.
- **Linker cannot find LLVM:** verify that the exported `LLVM` target in the
  selected installation refers to existing libraries. Do not hard-code a local
  library path in the project targets.

Native SURU object generation and linking are Milestone 6 work. A successful
Milestone 0 build proves the bootstrap executable and LLVM probe only; it does
not prove that `.suru` programs can be compiled.
