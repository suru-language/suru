# SURU

SURU is a new general-purpose programming language with an English-inspired syntax.

In development since 2026. The first release target is **SURU 0.1**.

## Status

SURU 0.1 is in active development. Current milestone progress:

| Area | Status |
|------|--------|
| Repository foundation | Implemented |
| Lexer | Implemented |
| Parser / AST | Implemented |
| Semantic analysis | Implemented |
| Intermediate representation | Implemented |
| LLVM backend | Implemented |
| Minimal runtime | Implemented |
| CLI | Implemented |
| 0.1 release | Ready (tag pending approval) |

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
./build/compiler/suru tokens tests/programs/valid/hello.suru
./build/compiler/suru check tests/programs/valid/hello.suru
./build/compiler/suru build tests/programs/valid/hello.suru
./tests/programs/valid/hello
./build/compiler/suru run examples/hello.suru
```

Run the test suite:

```bash
cd build && ctest --output-on-failure
```

## Language overview

```suru
craft main
    hold age as 25
    choose
        when age above 18
            show text{Adult}
        otherwise
            show text{Minor}
    finish choose
finish craft
```

See `docs/language/spec-0.1.md` for the full specification.

## Repository layout

- `compiler/` - the bootstrap C compiler
- `tests/` - automated test suite
- `docs/` - specification and architecture
- `examples/` - example SURU programs

## License

MIT. See `LICENSE`.
