# SURU 0.7 Self-Hosted Parser

Location: `compiler/selfhost/parser/`

| File | Role |
|------|------|
| `parser_model.suru` | `text_to_int`, `digit_value`, attribute escaping |
| `parser_state.suru` | Parser state, AST arena, token helpers, node helpers |
| `parser_expressions.soru` | Type names, builtin call names, precedence chain, collection literals |
| `parser.suru` | Statements, blocks, conditionals, loops, functions, program |
| `driver.suru` | Reads fixtures, lexes, parses, prints canonical records |

## AST representation

There are no structs in SURU and map values are homogeneous, so the AST uses
synchronized parallel arrays:

| Storage | Field |
|---------|-------|
| `ast_kind` (`List of Text`) | node kind |
| `ast_name` (`List of Text`) | identifier/declaration name |
| `ast_value` (`List of Text`) | literal/lexeme value |
| `ast_type` (`List of Text`) | declared or inferred type spelling |
| `ast_op` (`List of Text`) | operator spelling |
| `ast_line`, `ast_column` (`List of Int`) | source start |
| `ast_children` (`Map of Text to List of Int`) | node id text -> child ids |

A node id is its index in the arrays. `node_new` appends to all arrays and
registers an empty child list for the new id, so a node always has a consistent
child entry. `node_add_child` fetches the child list, appends, and replaces the
map entry. The representation is deterministic: no pointer values or hash
order appear in it.

Documented node kinds: `PROGRAM`, `FUNC_DECL`, `PARAM`, `VAR_DECL`, `ASSIGN`,
`SHOW`, `GIVE`, `INVOKE`, `CALL`, `CHOOSE`, `WHEN`, `OTHERWISE`, `REPEAT`,
`EACH`, `LEAVE`, `SKIP`, `LIST_LIT`, `SET_LIT`, `MAP_LIT`, `MAP_ENTRY`,
`EMPTY_COLLECTION`, `INDEX`, `BINARY`, `UNARY`, `IDENT`, `INT_LIT`, `TEXT_LIT`,
`BOOL_LIT`.

Fields per kind follow the C `AstNode` meaning: `name` for declarations and
callees, `value` for literals, `type` for declarations/parameters/empties, `op`
for binary/unary operators, and children in source order.

## Grammar

The parser covers the full 0.6 grammar: bindings, assignment, show, give,
invoke statements, choose/when/otherwise, repeat while, repeat each,
leave/skip, function declarations with parameters and return types, all
expression precedence levels, postfix `at`, invocation arguments and comma
rules, list/map/set literals, typed empties, nested collection types, and all
0.6 builtin call names. Named endings are validated (`finish choose`,
`finish repeat`, `finish weave`).

Parser nesting is limited by `ps_max_depth` (256); exceeding it reports
`nesting_too_deep` rather than exhausting the runtime stack.

## Canonical records

Both parsers print:

```
FILE <path>
OK (<KIND> "<name>" "<value>" "<type>" "<op>" <line> <column> <child>...)
ERROR <line> <column>
```

Only attributes present for a node are printed, in that fixed order, so
formatting differences cannot mask structural differences.

## Differential testing

`tests/selfhost/c_parser_dump.c` prints the C parser's canonical records.
`scripts/check-selfhost-parser.sh` builds the SURU frontend from
`compiler/selfhost/units.parser.manifest` and compares the full output
byte-for-byte over the shared fixture list. The SURU frontend uses only the SURU
lexer and parser; the C implementation is a separate reference process.

Current result: byte-identical records for the shared corpus
(`examples/{hello,arithmetic,functions}.suru`, the valid program fixtures, and
an invalid lexical fixture).

## Limitations

- Error recovery is limited: the parser stops at the first error.
- Diagnostics are classified (`unexpected_token`, `expected_statement`, ...)
  with line/column, not full expected/found messages.
- The parser is a prototype and does not replace the C frontend.
