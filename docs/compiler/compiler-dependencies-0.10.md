# Compiler dependencies (0.10)

What a SURU bootstrap still depends on that is not written in SURU.

## Dependencies

| Dependency | Used for | Self-hosted? |
|---|---|---|
| C bootstrap compiler (`suru`) | builds B0 from source | No (trust anchor) |
| `suru sir-build` (C/LLVM) | SIR -> object -> link B1/B2 | No |
| LLVM 21 | native code generation | No |
| C compiler + linker | object compilation / linking of the runtime | No |
| `runtime/suru_runtime.c` | program runtime (values, Text, collections) | No |

## What is self-hosted

The front/middle end that turns `combined.suru` into canonical SIR:
lexer, parser, semantic analyzer, IR construction, verification, optimization,
and SIR emission, all in `compiler/selfhost/` and driven by
`compiler/selfhost/driver/main.suru`.

## Boundary

The boundary is the SIR text format (`docs/ir/sir-interchange-1.md`): SURU
produces it, the C/LLVM backend consumes it. Everything upstream of SIR is
SURU; everything downstream (code generation, linking, runtime) is C/LLVM.

## Removing dependencies (future)

A self-hosted backend (roadmap stage 9 remainder) would consume SIR and emit
machine code in SURU, removing the LLVM dependency. The runtime would also
need a SURU implementation. Neither is part of 0.10; 0.10 establishes
reproducibility with the current boundary.
