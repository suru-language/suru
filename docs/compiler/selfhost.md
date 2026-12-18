# Self-Hosted Lexer Prototype

Location: `compiler/selfhost/lexer/`

| File | Role |
|------|------|
| `token_model.suru` | Keyword table and pure character/predicate helpers |
| `lexer.suru` | `lex_tokens_of(source)` returning a token list |
| `driver.suru` | Reads fixtures, prints canonical token records |

`lex_tokens_of` is a pure function: it takes a `Text` source and returns a
`List of Map of Text to Text` where each token has `kind`, `value`, `line`, and
`column` fields. Error tokens use kind `ERROR` and a class such as
`unterminated_text`, `invalid_escape`, `unknown_word`, or `unexpected_char`.

## Why it is pure

Mutable top-level collection globals are not reliably shared across functions in
the 0.6 compiler (function bodies receive fresh stack slots). The prototype
therefore keeps all lexer state local to one function and passes the source in
explicitly. This is documented as a known limitation; see the 0.6 report.

## Build and test

`scripts/build-selfhost.sh` concatenates the three units and compiles them with
the current compiler. `scripts/check-selfhost-lexer.sh` builds the unit, runs it,
and compares its output byte-for-byte with
`tests/selfhost/c_lexer_dump.c`.

The differential corpus covers the example programs, the valid program
fixtures, and the invalid lexical fixtures. The C and SURU lexers agree on token
kinds, values, line/column positions, and error classes for that corpus.

## Efficiency note

`invoke at using text, index` is O(n) in code points, so the prototype is
quadratic on large inputs. This is acceptable for a prototype; a shared cursor
or slicing primitive is a future optimization.

## See also

The self-hosted parser is documented in `selfhost-parser.md`, the
self-hosted semantic analyzer (including `use`/`share` module resolution) in
`selfhost-semantic.md`, and self-hosted IR construction in `selfhost-ir.md`.
