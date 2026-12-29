# Machine-Readable Diagnostics — Implementation Plan

**Target:** SURU 0.19.x  
**Status:** Engineering plan; no CLI behavior is implemented by this document.  
**Protocol:** [Diagnostics Schema v1](diagnostics-v1.md)  
**Tracking:** https://github.com/suru-language/suru/issues/2

## 1. Source inspection findings

The current C implementation has several useful foundations, but does not yet expose a unified diagnostic model:

- `Token` in `compiler/include/suru/lexer.h` contains a token kind and 1-based start line/column only. It has no end position or source identity.
- `Parser` exposes one error message and one line/column location through `parser_error()`, `parser_error_line()` and `parser_error_column()`.
- `SemAnalyzer` exposes an array of formatted strings through `sem_error()`; callers must not parse these strings to build protocol output.
- `modules_load_program()` returns a merged AST and one formatted error string. Module loading and AST rewriting currently lose the per-node source-file identity needed for accurate diagnostics after modules are merged.
- `cmd_check()` in `compiler/src/main.c` currently writes module and semantic errors to stderr and returns a process status. There is no JSON writer or `--diagnostics=json` option.

These findings mean that adding a JSON serializer alone would not meet the protocol. Source spans, diagnostic records and module provenance must be introduced first.

## 2. Required internal model

Add an internal diagnostic representation independent of terminal formatting:

- stable code string;
- severity enum;
- owned message;
- source path;
- optional start/end source positions;
- optional related-information records.

Use a single collector with explicit ownership and cleanup. Lexer, parser, module loader and semantic analysis should report through phase-appropriate APIs. Do not generate codes by matching message text.

The model should be usable by both human-readable and JSON renderers. Existing default CLI output should remain compatible during the first implementation.

## 3. Implementation sequence

### Phase A — Source identity and spans

1. Introduce a source-file record that owns or references the path and source buffer metadata.
2. Add an end-exclusive span type with 1-based line and UTF-8 byte-column coordinates.
3. Extend tokens and AST nodes (or attach a stable side-table keyed by node identity) with source identity and spans.
4. Ensure parser-created nodes inherit spans from their relevant tokens.
5. Preserve source identity when modules are loaded, rewritten, and merged.
6. Add tests for LF, CRLF, multibyte UTF-8, end-of-file and zero-width insertion spans.

**Exit condition:** every parser and semantic diagnostic that has a source location can identify the original file and exact span. Do not emit guessed end positions.

### Phase B — Diagnostic APIs

1. Add a diagnostic header/source module, for example `compiler/include/suru/diagnostic.h` and `compiler/src/diagnostic/diagnostic.c`.
2. Define severity and diagnostic record types.
3. Add collector initialization, append, related-information append, deterministic sort and disposal functions.
4. Assign stable codes at each diagnostic creation site.
5. Convert parser and semantic error storage from formatted strings to structured records, retaining compatibility accessors where required.
6. Convert module-loader errors to structured records, including the importing `use` location for missing modules and cycles.
7. Keep memory ownership explicit; no borrowed message/path may outlive its source owner.

**Exit condition:** the compiler can render current diagnostics without parsing formatted strings.

### Phase C — JSON CLI protocol

1. Extend `suru check` option parsing to accept `--diagnostics=json` without changing the existing invocation.
2. Route all source diagnostics to the collector.
3. Sort diagnostics using the schema's canonical ordering.
4. Serialize exactly one UTF-8 JSON envelope to stdout, including a successful empty-diagnostics response.
5. Keep process-level failures on stderr; never print progress or human diagnostics into JSON stdout.
6. Return exit status 0 for no errors, 1 for source errors, and 2 for usage errors as defined by schema v1.
7. Reject unsupported diagnostic formats explicitly.

**Exit condition:** clean and invalid source both produce parseable complete JSON, with documented exit statuses.

### Phase D — Acceptance tests

Add CLI-level tests that execute the real compiler and parse stdout as JSON. Cover:

- valid source and empty array;
- lexical, parser, module and semantic errors;
- multiple diagnostics in one file;
- missing imported file and import cycle;
- a semantic error originating in an imported module;
- paths with spaces and non-ASCII characters;
- Unicode preceding and following a diagnostic;
- LF and CRLF;
- deterministic repeated output;
- stdout purity, stderr behavior and exit codes;
- regression test proving default `suru check file.suru` output remains compatible.

Tests must assert schema fields and source locations, not merely search for a message substring.

### Phase E — VS Code adapter

Only after the compiler protocol is implemented and tested:

1. Invoke `suru check --diagnostics=json <file>` from the extension.
2. Parse and validate `schemaVersion`, required fields and position encoding.
3. Resolve relative paths against the compiler process working directory.
4. Convert UTF-8 byte columns to VS Code UTF-16 offsets using the exact source line.
5. Publish diagnostics to the Problems panel and clear stale diagnostics on successful checks or document close.
6. Surface malformed JSON, unsupported schema versions and compiler process failures as extension output, not fabricated source diagnostics.

Do not parse human-readable compiler messages or infer codes from message text.

## 4. Risks and design constraints

- **Merged module AST:** source identity must survive module rewriting. A single entry-file path is insufficient.
- **Token end positions:** calculating an end column from message length is incorrect. Capture token/source spans at lexing time.
- **Unicode:** UTF-8 byte columns cannot be passed directly to VS Code's UTF-16-based document positions.
- **Compatibility:** JSON mode is opt-in; existing command behavior must remain stable.
- **Determinism:** never rely on hash-table traversal or pointer order.
- **Memory safety:** collector and source ownership must be explicit; all failure paths must release partially constructed records.
- **Scope:** begin with `check`. Build and run diagnostics can adopt the same envelope later.

## 5. Definition of done

The work is complete only when:

- the CLI documents and supports `suru check --diagnostics=json file.suru`;
- schema v1 is implemented rather than merely documented;
- every required diagnostic class has a stable code;
- source spans and module provenance are accurate;
- all acceptance tests pass;
- existing human-readable `suru check` behavior is preserved; and
- the VS Code extension consumes the protocol and displays correct Problems locations.

Until then, structured diagnostics must be described as planned, not available.
