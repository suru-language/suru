# SURU compiler architecture

## Intended pipeline

```text
.suru source
    |
    v
source file handling -> lexer -> parser + AST -> semantic analysis
    |
    v
SURU-owned IR -> IR verification -> backend interface
    |
    v
LLVM adapter -> native object -> native linker -> executable
```

Diagnostics and source locations are shared concerns across the front end and
later stages. The runtime API will remain separate from compiler internals.
Optimization will be introduced only when there is verified IR to optimize.

## Milestone 0 implementation status

| Component | Status | Current substance |
| --- | --- | --- |
| CLI shell | Implemented | `suru version`, strict usage errors, exit codes |
| Backend interface | Implemented | Backend information and initialization probe |
| LLVM adapter | Implemented | LLVM 21.1.8 identity and context create/dispose |
| Automated tests | Implemented | Backend unit test and CLI behavior tests |
| Source handling, lexer, parser, AST | Deferred | Milestones 1–3 |
| Semantic analysis | Deferred | Milestone 4 |
| SURU IR and verifier | Deferred | Milestone 5 |
| LLVM IR/object emission and native linking | Deferred | Milestone 6 |
| Runtime | Deferred | Milestone 7 |
| `check`, `build`, and `run` | Deferred | Milestone 8 |

Implemented in this table means the Milestone 0 behavior exists and is covered
by the automated suite; it does not imply completion of deferred stages.

## Backend boundary

`suru/backend.h` contains only C11 and SURU-owned declarations. The executable
links against that interface and has no LLVM include path. LLVM headers and the
LLVM C API are confined to `compiler/src/backend/llvm/backend_llvm.c`.

The later SURU IR must not import LLVM data structures, type enums, or ownership
rules. The backend adapter will translate verified SURU IR into backend-specific
objects. This permits another backend to be added without making LLVM IR the
compiler's only internal representation.

## Source layout

The current C bootstrap implementation lives in `compiler/`:

- `include/suru/` for public C11 interfaces;
- `src/main.c` for CLI dispatch;
- `src/backend/llvm/` for the isolated backend adapter.

`bootstrap/stage0/c-bootstrap/` records stage-0 ownership and dependencies; it
does not duplicate compiler sources. Empty future module directories are not
created until they contain real implementations.
