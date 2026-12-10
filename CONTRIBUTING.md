# Contributing to SURU

## Milestone discipline

Implement one approved milestone at a time. Do not add syntax or features merely
to make the language appear complete. Language changes require a synchronized
specification and representative positive and negative tests. Deferred
functionality must produce an honest diagnostic rather than placeholder success.

Use the milestone status labels **Implemented**, **Partial**, **Designed**,
**Deferred**, and **Blocked** as defined in the implementation roadmap. Mark
work Implemented only after its code and tests have actually run successfully.

## Build and test

Configure and test from the repository root:

```sh
cmake -S . -B build -G Ninja \
  -DCMAKE_BUILD_TYPE=Debug \
  -DLLVM_DIR=/usr/lib/llvm-21/lib/cmake/llvm
cmake --build build
ctest --test-dir build --output-on-failure
```

Use a separate build directory for a clean-build check. All registered tests
must pass before advancing a milestone. Add regression tests for fixed defects
and behavior tests for new functionality; file-existence checks are not tests
of compiler behavior.

## C bootstrap conventions

- Use C11 without compiler-specific language extensions.
- Keep modules small and responsibilities focused.
- Enable the project warning flags and resolve warnings introduced by a change.
- Handle allocation, backend, process, and I/O failures explicitly.
- Keep LLVM headers and types inside `compiler/src/backend/llvm/`. Public
  compiler interfaces and SURU-owned IR must remain backend-independent.
- Do not make Python or another host language a compiler/runtime requirement.
- Match the existing include guards, naming, formatting, and error-reporting
  style.

Update architecture, build, specification, and decision documents when the
corresponding implementation changes. Do not claim that SURU is self-hosting or
that native `.suru` compilation works until real executables have been generated
and exercised by tests.
