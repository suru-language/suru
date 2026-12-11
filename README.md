# SURU

<p align="center">
  <img src="docs/assets/logo.png" alt="SURU Programming Language" width="600"/>
</p>

SURU is a new general-purpose programming language with an English-inspired syntax.

The first release, **SURU 0.1.0**, established the compiler pipeline (lexer,
parser, semantic analysis, SURU IR, LLVM backend, runtime, CLI, tests).
**SURU 0.2.0** adds typed functions with parameters and return values, loops
with `leave`/`skip`, top-level program statements as the entry model, and a
conservative IR optimizer.

## Status (0.2.0-dev)

| Area | Status |
|------|--------|
| Lexer | Implemented |
| Parser / AST | Implemented (0.2 grammar: `weave`, `taking`/`gives`, parens, loops) |
| Semantic analysis | Implemented (signatures, arity/types, return paths, globals) |
| Intermediate representation | Implemented (typed functions, calls, returns, loops/back-edges) |
| IR verifier | Implemented (signatures, arity, return types, CFG) |
| Optimizer | Implemented (`-O0` default, `-O1` conservative passes) |
| LLVM backend | Implemented (params, calls, returns, PIC objects) |
| Minimal runtime | Implemented (`show` primitives) |
| CLI | Implemented (`version/tokens/check/ir/build/run`, `-O0/-O1`) |
| 0.2.0 release | Ready (tag pending approval) |

## Building

Requirements: CMake 3.10+, a C11 compiler, Ninja, and LLVM 21
(`llvm-config-21` on PATH).

```bash
mkdir build && cd build
cmake -G Ninja ..
ninja
```

## Using the compiler

```bash
./build/compiler/suru version
./build/compiler/suru check  examples/hello.suru
./build/compiler/suru ir     examples/hello.suru --optimized
./build/compiler/suru build  examples/hello.suru -o /tmp/hello -O1
./build/compiler/suru run    examples/functions.suru
```

Run the test suite:

```bash
cd build && ctest --output-on-failure
```

Reproduce the preserved v0.1.0 baseline (from its git tag):

```bash
./scripts/test-v010-baseline.sh
```

## Language example (0.2)

```suru
weave add taking left as Int, right as Int gives Int
    give left plus right
finish weave

vary count as 1
repeat while count at most 3
    show invoke add using count, 10
    set count to count plus 1
finish repeat
```

Top-level statements are the program body (no `main` function). Functions are
declared with `weave` and ended with `finish weave`.

See `docs/language/spec-0.2.md` for the full specification.

## Repository layout

- `compiler/` - the bootstrap C compiler
- `runtime/` - minimal runtime library
- `tests/` - automated test suites
- `scripts/` - baseline, CLI, and optimization-equivalence checks
- `docs/` - specification, architecture, optimizer, decision records
- `examples/` - example SURU programs

## License

MIT. See `LICENSE`.
