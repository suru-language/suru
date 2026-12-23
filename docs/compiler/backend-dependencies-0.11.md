# SURU Backend Dependencies (0.11)

Status: complete (0.11). What the 0.11.0 SURU-written backend still depends on
that is not written in SURU.

## 1. Dependency table

| Dependency | Used for | Self-hosted? |
|---|---|---|
| C bootstrap compiler (`suru`) | builds B0 and the SURU-written backend units | No (trust anchor) |
| C reference backend (`backend.c` + `suru sir-build`) | reference implementation and fallback | No |
| SURU pipeline (lexer→...→SIR) | front end / middle end feeding the backend | Yes |
| `opt` (LLVM 21.1.8) | `.ll` verification (`-passes=verify`) | No (toolchain) |
| `llc` (LLVM 21.1.8) | LLVM IR → object file | No (toolchain) |
| host C compiler + GNU ld | object linking with the runtime | No |
| `runtime/suru_runtime.c` | program runtime (values, Text, collections) | No |

LLVM 21.1.8 is the 0.10.0 baseline version; no new version requirement is
introduced.

## 2. Independence boundary

- The SURU-written backend generates the `.ll` text itself from the verified
  `ir_mod_*` snapshot; it never calls the C backend.
- The C backend is used only to *build the initial executable containing* the
  SURU backend (bootstrapping the backend), and remains available as the
  reference/fallback.
- `.ll` → object → executable is delegated to the external LLVM tools and the
  host linker, orchestrated by `scripts/build-llvm-backend.sh`.
- The C runtime remains the reference runtime and its ABI is preserved.

## 4. Performance note

On the canonical compiler source (12,013 lines -> 39,999 SIR lines -> 84,042
LLVM IR lines), the new backend takes about 80.6 s end to end (79.2 s in the
SURU-written LLVM emission, 127 ms opt verify, 1.2 s llc, 21 ms link) versus
1.33 s for the C reference `suru sir-build -O0` on the same SIR. The ~60x
regression is dominated by Text/collection construction inside the
self-hosted emitter; see `reports/bench-llvm-backend-0.11.md`. Correctness
gates (differential execution, opt verify, self-build fixpoint) pass at both
`-O0` and `-O1`.

## 5. What this means for self-hosting

The backend is "SURU-written and self-executing" but not C-free: the C
bootstrap compiler, C runtime, and LLVM tools remain. `backend-bootstrap-0.11.md`
distinguishes these levels (SURU-written backend / C bootstrap / C reference
backend / LLVM tools / C runtime) and does not claim full self-hosting.
