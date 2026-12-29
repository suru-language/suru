# Machine-Readable Compiler Diagnostics — Schema v1

**Status:** Design proposal for SURU 0.19.x. This document does not describe an
implemented CLI feature. The implementation is tracked by
[suru-language/suru#2](https://github.com/suru-language/suru/issues/2).

## 1. Goals

The compiler is the authority for lexical, syntactic, module-resolution and
semantic diagnostics. Editor integrations must consume compiler diagnostics;
they must not duplicate SURU parsing or semantic analysis.

Schema v1 must:

- emit valid JSON for both successful and unsuccessful checks;
- provide stable diagnostic codes, severity, message, source path and range;
- represent related locations without encoding them into message strings;
- remain deterministic for identical source and compiler inputs;
- keep machine-readable output separate from human-readable output; and
- make position encoding explicit so clients can convert positions correctly.

The initial supported command is `check`. Diagnostics for `build` and `run`
may be added later without changing the v1 envelope.

## 2. Proposed CLI

Proposed syntax:

```sh
suru check --diagnostics=json path/to/program.suru
```

The existing `suru check <file>` behavior remains unchanged. The new option is
not available until implemented and documented by the compiler.

When JSON diagnostics are requested:

- stdout contains exactly one UTF-8 JSON document followed by a newline;
- no banners, progress messages, paths or human-readable diagnostics are
  printed to stdout outside that document;
- stderr is reserved for process-level failures that prevent the compiler from
  producing a protocol document;
- the process exits with 0 when the check has no error diagnostics, 1 when
  source diagnostics contain errors, and 2 for command-line usage errors;
- a completed check with source errors still emits a complete JSON document.

## 3. Schema v1 envelope

```json
{
  "schemaVersion": 1,
  "compilerVersion": "0.19.0",
  "command": "check",
  "status": "error",
  "positionEncoding": "utf-8-byte",
  "diagnostics": [
    {
      "code": "SURU-SEM-0001",
      "severity": "error",
      "message": "undefined identifier 'total'",
      "source": {
        "path": "examples/account.suru"
      },
      "range": {
        "start": { "line": 4, "column": 10 },
        "end": { "line": 4, "column": 15 }
      },
      "relatedInformation": []
    }
  ]
}
```

### Required envelope fields

| Field | Type | Meaning |
|---|---|---|
| `schemaVersion` | integer | Protocol schema version. Must be `1` for this document. |
| `compilerVersion` | string | Exact compiler version producing the document. |
| `command` | string | Command that produced the diagnostics; initially `check`. |
| `status` | string | `ok` when there are no error diagnostics; otherwise `error`. |
| `positionEncoding` | string | `utf-8-byte` for v1. |
| `diagnostics` | array | Diagnostics in deterministic order; an empty array is valid. |

A successful check must still emit the envelope with `status: "ok"` and an
empty `diagnostics` array. Clients must reject unsupported schema versions
rather than guessing at their meaning.

### Diagnostic fields

| Field | Type | Meaning |
|---|---|---|
| `code` | string | Stable identifier; never derive it by parsing the message. |
| `severity` | string | `error`, `warning`, `information` or `hint`. |
| `message` | string | Human-readable explanation. |
| `source` | object | Source file associated with this diagnostic. |
| `range` | object or null | Start-inclusive, end-exclusive source range; null when no source position exists. |
| `relatedInformation` | array | Optional explanatory locations in this or another source file. |

A source object has one required field, `path`, containing the path used by the
compiler for the relevant source file. Paths may be absolute or relative to the
compiler working directory. Clients must resolve relative paths against the
working directory used to start the compiler; they must not assume the path is
relative to the extension installation directory.

A range has `start` and `end` positions. Each position has 1-based integer
`line` and `column` values. A null range is reserved for diagnostics such as
an input-file open failure when no source position exists. A zero-width range
is valid for an insertion point.

Each related-information item has:

- `source.path`: the related source file path;
- `range`: a source range, or null if no location is available; and
- `message`: a concise explanation of the relationship.

Unknown optional fields must be ignored by clients. Required fields and their
types must not change within schema v1.

## 4. Position encoding and editor conversion

The current lexer stores 1-based line and column values. Its column counter
advances for each input byte, so the compiler's existing columns are UTF-8
byte columns, not Unicode scalar-value columns and not UTF-16 code units.

Schema v1 therefore declares `positionEncoding: "utf-8-byte"` and preserves
1-based compiler coordinates. Ranges are end-exclusive. The compiler must
calculate range ends using source spans, not by guessing from message length.

The VS Code adapter must convert each compiler position to the position
encoding negotiated with the language client. For VS Code documents, this
means converting the UTF-8 byte column on the relevant line to a UTF-16 code
unit offset. It must not pass compiler columns directly to the VS Code
Diagnostic API.

The implementation must test positions before and after non-ASCII characters,
including multi-byte UTF-8 text, and must define behavior for CRLF line endings.
Invalid UTF-8 source handling must be explicit; a client must not silently
reinterpret invalid byte sequences as valid character offsets.

The current parser and semantic interfaces primarily expose point locations.
Implementation work must add or preserve end positions for tokens and AST
nodes (or an equivalent source-span representation) before claiming that
non-zero ranges are exact.

## 5. Stable diagnostic codes

Codes identify diagnostic classes, not wording. Messages may become clearer
without changing a code. Once a code is released, it must not be reassigned to
a different condition.

The following namespace is proposed:

| Prefix | Area |
|---|---|
| `SURU-IO-` | Source input and file access |
| `SURU-LEX-` | Lexical errors |
| `SURU-PARSE-` | Syntax and parser errors |
| `SURU-MOD-` | Module resolution and import errors |
| `SURU-SEM-` | Semantic validation errors |
| `SURU-INT-` | Compiler-internal failures |

The initial implementation may introduce a general code for a category when
necessary, but it must assign codes at the point where the diagnostic is
created. It must not infer codes from existing human-readable strings. The
code registry should be maintained in compiler source and covered by tests.

## 6. Source provenance for modules

Module loading currently parses imported files and merges their AST into the
entry program. Diagnostics must identify the file in which the problem
originated, not automatically attribute every semantic error to the entry
file.

The implementation must preserve source-file provenance through module
loading and semantic analysis. A diagnostic caused by a declaration in an
imported module must use that module's path and source range. Module-resolution
errors should point to the importing `use` declaration when available.
Related information may identify the import site or the declaration involved.

## 7. Ordering and determinism

Diagnostics must be emitted in a deterministic order. The canonical order is:

1. normalized source path, compared by UTF-8 byte order;
2. start line;
3. start column;
4. diagnostic code; and
5. message as a final tie-breaker.

Diagnostics at the same source position must not depend on hash-table iteration,
memory addresses or nondeterministic module traversal. The compiler should
preserve separate diagnostics rather than concatenating them into one message.

JSON must be valid UTF-8. Strings must be escaped according to JSON rules.
Whitespace and object-key order are not semantically significant.

## 8. Initial diagnostic coverage

Schema v1 implementation should cover at least:

- source and imported-module file access failures;
- lexical errors, including unexpected characters, invalid escapes and
  unterminated text or comments;
- parser errors;
- module resolution, duplicate import and module-cycle errors; and
- semantic validation errors.

The compiler must return a JSON document for both clean and invalid source
checks. A compiler-internal failure that prevents a meaningful check result
must be reported to stderr and use the documented process-level failure exit
code; it must not produce malformed or partial JSON.

## 9. Compatibility and tests

The implementation must retain the current human-readable output for
`suru check <file>`. The JSON mode is opt-in and must not change the default
CLI experience.

Required tests include:

- valid source with an empty diagnostics array;
- one and multiple diagnostics in one file;
- lexical, parser, module and semantic diagnostics;
- paths containing spaces and non-ASCII path characters;
- Unicode before and after a diagnostic range;
- end-of-file and multi-line ranges;
- CRLF and LF source files;
- imported-module diagnostics whose path is not the entry file;
- deterministic output across repeated runs; and
- JSON parsing plus exit-code assertions.

The VS Code extension should consume this protocol in its diagnostics
milestone. It must not scrape human-readable compiler output or parse error
messages to infer codes or locations.

## 10. Current implementation status

As of the SURU 0.19.0 source inspected for this proposal:

- `suru check <file>` accepts a source path and emits human-readable errors;
- parser diagnostics expose a message, line and column;
- semantic diagnostics are exposed as formatted strings containing
  `file:line:column`;
- module loading returns a formatted error string; and
- no `--diagnostics=json` option or schema-v1 JSON writer is implemented.

This document is a design proposal only. Do not advertise structured
diagnostics as an available compiler feature until the CLI, schema writer,
source spans, module provenance and acceptance tests have been implemented.
