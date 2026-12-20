# SURU Self-Hosting Roadmap

This document records the staged migration from the C11 bootstrap compiler to a
compiler written in SURU. It is directional; a stage is complete only when its
implementation is compiled by SURU, tested, and shown equivalent to the C
component on shared fixtures.

| Stage | Component | Status in 0.9 |
|-------|-----------|---------------|
| 1 | Lexer | **Prototype complete.** `compiler/selfhost/lexer` matches the C lexer's canonical output, including `use`/`share` keywords, `.`, and the 0.9 process builtins. |
| 2 | Parser | **Prototype complete.** `compiler/selfhost/parser` covers the 0.8 grammar (`use`, `share`, dotted module references) and the 0.9 builtins, and matches the C parser's canonical AST records on the shared corpus. |
| 3 | Type checker / semantic analysis | **Prototype complete.** `compiler/selfhost/semantic` matches the C analyzer's canonical semantic records on the shared corpus, including `use`/`share` module resolution (corpus registry and real filesystem modes) and the process builtins; the semantic-to-IR handoff store is populated (M3). |
| 4 | IR construction | **Prototype complete.** `compiler/selfhost/ir` emits canonical IR text that is byte-identical to `suru ir` over the shared corpus: expressions, typed functions, globals, `repeat while`/`repeat each`, `choose`, builtins (including `args.count`, `args.arg`, `fail_with`, `file.exists`), collection mutation, module programs (`use`/`share`), and scope-exact ownership releases (`give`, `leave`/`skip`, function end, entry end, hidden loop slots, parameter releases). |
| 5 | IR verification | **Prototype complete.** `compiler/selfhost/verify` accepts the whole corpus and classifies 12 malformed in-memory fixtures with canonical error classes (M5). |
| 6 | Optimization | **Prototype complete.** `compiler/selfhost/optimizer` ports the C passes and produces byte-identical `-O1` IR to `suru ir --optimized` (M6). |
| 7 | Backend interface | **Prototype complete via SIR.** `suru sir-build` reads SIR 1 into the C `IrModule`, then runs the C verifier, optimizer, and LLVM backend with no C front end (M7/M8). |
| 8 | Compiler driver | **Prototype complete.** `compiler/selfhost/driver/main.suru` runs the whole pipeline on one entry file and emits `ast\|sem\|ir\|ir-verified\|optimized\|sir` with `-O0/-O1`, reproducing the C reference streams byte-for-byte (M9). |
| 9 | Bootstrap | **Not started.** The SURU pipeline is still compiled by the C bootstrap compiler (`scripts/build-selfhost.sh`). A SURU-written driver invoking the SURU stages as one executable exists, but self-compilation (the compiler compiled by itself) is deferred. |

## Ground rules

- C remains the bootstrap language until a SURU implementation performs the
  component's job independently.
- LLVM stays behind `compiler/src/backend/backend.c`; no LLVM type may appear in
  the SURU IR.
- A prototype must be compiled by the current compiler and tested against the C
  implementation. Source files existing is not completion.
- Implementing a lexer or parser in SURU is not self-hosting.

## Prerequisites added in 0.6

- `invoke at using text, index` for code-point access.
- `invoke gather using list-of-text` for single-allocation assembly.
- `invoke read_text using path` for source input.

## Prerequisites added in 0.7

- Shared global storage across function calls, with a defined
  init-before-use trap.
- `repeat each` over Text with O(n) sequential traversal.
- O(1) cached Text length.
- Manifest-based, reproducible multi-file self-hosted builds.

## Prerequisites added in 0.8

- Modules: `use`, `share`, dotted references, and the module loader in the C
  reference compiler (`modules-spec-0.8.md`).
- `compiler/selfhost/semantic` prototype with a differential harness against
  the C analyzer (`scripts/check-selfhost-semantic.sh`).
- `compiler/selfhost/ir` prototype with a differential harness against
  `suru ir` (`scripts/check-selfhost-ir.sh`, `selfhost_ir` CTest).

## Prerequisites added in 0.9

- Process builtins: `argument_count`, `argument`, `fail_with`, `file_exists`
  (`spec-0.9.md`), enough for a SURU-written driver to read its command line,
  test paths, and exit with a status.
- Stage status/exit-code contract for the integrated pipeline
  (`docs/compiler/selfhost-pipeline-0.9.md`).
- The integrated driver (`compiler/selfhost/driver/main.suru`) with
  `--emit=ast|sem|ir|ir-verified|optimized|sir` and `-O0/-O1`, differentially
  checked against `c_parser_dump`, `c_semantic_dump`, and `suru ir`, plus the
  SIR 1 interchange format and `suru sir-build` backend handoff.

## Next step

Stages 1-8 are prototype-complete and differentially green over the shared
corpus; the compiler is not yet self-hosting because it is still *built by*
the C bootstrap compiler. The remaining work for full self-hosting is stage 9
(bootstrap): have the SURU-written driver compile the SURU stage sources to a
native executable (or through `suru sir-build`), then compile itself. The
self-hosted driver can already build its own stage sources via `--emit=sir` +
`suru sir-build`; the bootstrap milestone is to replace the C-built
`build-selfhost.sh` output with that round trip and prove it reproducible.

