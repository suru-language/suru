# SURU Backend Dependencies (0.11)

Status: draft (M0). What the 0.11.0 SURU-written backend still depends on that
is not written in SURU.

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

## 3. What this means for self-hosting

The backend is "SURU-written and self-executing" but not C-free: the C
bootstrap compiler, C runtime, and LLVM tools remain. The report and
`backend-bootstrap-0.11.md` distinguish these levels and do not claim full
self-hosting.
