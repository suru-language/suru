# Compiler Architecture

This document describes the internal design of the SURU bootstrap compiler (written in C). It is updated in milestone order.

## Pipeline

```
source -> source loader -> lexer -> parser -> AST
       -> semantic analysis -> IR -> IR verify -> LLVM backend -> object
       -> native linker -> executable
```

## Compiler components

1. Source file handling (`compiler/src/source/`)
2. Lexer (`compiler/src/lexer/`)
3. Parser (`compiler/src/parser/`)
4. AST (`compiler/src/ast/`)
5. Semantic analysis (`compiler/src/semantic/`)
6. Intermediate Representation (`compiler/src/ir/`)
7. IR verification (part of `ir/`)
8. LLVM backend (`compiler/src/backend/`)
9. Native linking (driven by CLI)
10. Diagnostics (`compiler/src/diagnostics/`)

## Key principles

- The IR is SURU-owned and independent of LLVM types/APIs.
- The LLVM backend is isolated behind a stable interface so another backend can be added later.
- LLVM 21 is pinned for development.

## Current status

Only the lexer is implemented (Milestone 2). The rest are placeholders.
