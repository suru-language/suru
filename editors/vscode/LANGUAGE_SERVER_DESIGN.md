# SURU Language Server Design

Status: proposed architecture for a future milestone. This document does not
claim that language-server functionality exists in SURU 0.19.0 or in the
SURU for VS Code 0.1.0 extension.

## 1. Goal

Build one editor-independent SURU language server that can serve Visual Studio
Code and other Language Server Protocol (LSP) clients. The language server
must use the compiler's authoritative lexer, parser, module loader and
semantic analysis rather than maintaining a second, divergent implementation
of SURU syntax and type rules.

## 2. Architecture

```text
VS Code / Neovim / Zed / other LSP clients
                 |
                 | Language Server Protocol (JSON-RPC)
                 v
          SURU language server
                 |
                 | compiler service interface
                 v
       SURU compiler frontend services
       - document/source manager
       - lexer and parser
       - module resolution
       - semantic analysis
       - source map and diagnostics
                 |
                 v
          SURU specifications
```

The VS Code extension remains a thin client. It should not implement a second
parser, type checker or module resolver.

## 3. Implementation boundary

The language-server process may initially be implemented in a language with
mature LSP libraries. That implementation choice must not make SURU's compiler
or language semantics dependent on that host language.

The long-term interface should be a stable compiler service API or protocol.
The compiler remains the authority for parsing, semantic validation,
diagnostic codes and source locations.

Avoid starting a separate full compiler implementation inside the extension.

## 4. Required compiler interface

Before semantic diagnostics are shown as editor squiggles, the compiler needs
a stable machine-readable diagnostic contract.

A future CLI interface could be specified as:

```text
suru check --diagnostics=json path/to/program.suru
```

This command and option are proposals only; they are not supported by the
current compiler unless separately implemented and documented.

The JSON format should provide:

- a schema version;
- source URI or path;
- stable diagnostic code;
- severity (error, warning, information, hint);
- human-readable message;
- start and end positions;
- optional related locations and notes;
- deterministic ordering.

Use one documented position convention. LSP uses zero-based line and
character positions; compiler diagnostics may use one-based line and column.
The adapter must convert explicitly and test the conversion.

The JSON output must be valid even when there are no diagnostics. Protocol
data must not be mixed with human-oriented build logs on stdout.

## 5. Initial LSP capabilities

Implement in this order:

1. Document synchronization and open/change/close lifecycle.
2. Parse and semantic diagnostics.
3. Completion for language keywords and known declarations.
4. Hover information for declarations, types and builtins.
5. Document symbols and outline.
6. Go to definition and find references.
7. Semantic tokens based on compiler tokens and symbol information.
8. Formatting only after a canonical formatter and formatting rules exist.

Completion and hover must not suggest syntax that the current compiler rejects.

## 6. Incremental analysis and module handling

Start with full-document analysis on save and debounced changes. Do not promise
incremental parsing until the compiler exposes a safe invalidation model.

The server must:
- respect the existing `use` / `share` module semantics;
- resolve imported modules consistently with the compiler;
- avoid executing user programs during analysis;
- report unresolved modules as diagnostics;
- avoid stale results after a document changes;
- bound work and memory for malformed or very large source files.

## 7. Error and process handling

The VS Code extension should detect a missing compiler or language server and
show an actionable message. It must not silently swallow process failures.

The language server should use LSP framing over stdin/stdout. Logs belong on
stderr. It must handle cancellation, shutdown and exit requests, and should
not run source programs as part of diagnostics.

## 8. Acceptance criteria

A first LSP release is ready when:

- valid SURU files produce no false syntax diagnostics;
- invalid programs produce compiler-consistent diagnostics with correct ranges;
- diagnostics update after edits and are cleared after fixes;
- module diagnostics match compiler CLI behavior;
- completion and hover only expose valid, current declarations and builtins;
- the server works independently of VS Code through standard LSP transport;
- protocol tests cover malformed messages, cancellation and shutdown;
- Linux, macOS and Windows execution are tested.

## 9. Non-goals for the first LSP release

- Debug Adapter Protocol integration;
- code generation or execution on each keystroke;
- automatic code changes that alter source semantics;
- a second parser or independent semantic checker;
- AI code generation or AI-specific features.

## 10. Versioned milestones

- LSP 0.1: document lifecycle and diagnostics.
- LSP 0.2: completion, hover and document symbols.
- LSP 0.3: definition, references and semantic tokens.
- LSP 0.4: workspace/module analysis and improved incremental updates.
- LSP 1.0: stable protocol, cross-editor support and documented compatibility.

These milestones are proposals and should be scheduled only after the compiler
diagnostic interface is specified and implemented.
