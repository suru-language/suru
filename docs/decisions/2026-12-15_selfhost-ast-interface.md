# SURU 0.8 Self-Hosted AST Interface

Date: 2026-12-15

## Decision

Retain the 0.7 parallel-array AST storage and expose it only through a
documented SURU accessor interface. Downstream compiler stages (semantic
analysis, IR construction, verification, optimization) must use those
accessors, never raw array indices.

## Storage (unchanged internally)

| Array | Element | Meaning |
|-------|---------|---------|
| `ast_kind` | Text | node kind |
| `ast_name` | Text | declaration/callee/identifier name |
| `ast_value` | Text | literal or lexeme value |
| `ast_type` | Text | declared or inferred type spelling |
| `ast_op` | Text | operator spelling |
| `ast_line`, `ast_column` | Int | source start |
| `ast_children` | Map of Text to List of Int | node id text -> child ids |

Node ids are list indices: deterministic, unique, and never memory addresses.

## Field schema (fixed five attributes)

Every node kind documents which attributes are meaningful:

| Kind | name | value | type | op | children |
|------|------|-------|------|----|----------|
| `PROGRAM` | | | | | top-level statements then functions |
| `FUNC_DECL` | function name | | return type | | params, then body statements |
| `PARAM` | parameter name | | parameter type | | |
| `VAR_DECL` | binding name | | | | initializer expression |
| `ASSIGN` | target name | | | | assigned value |
| `SHOW` | | | | | displayed expression |
| `GIVE` | | | | | returned expression (optional) |
| `INVOKE` | callee | | | | arguments |
| `CALL` | callee | | | | arguments |
| `CHOOSE` | | | | | when/otherwise arms |
| `WHEN` | | | | | condition, then body |
| `OTHERWISE` | | | | | body |
| `REPEAT` | | | | | condition, then body |
| `EACH` | loop variable | | element type | | collection, then body |
| `LEAVE`, `SKIP` | | | | | |
| `LIST_LIT`, `SET_LIT` | | | element type | | elements |
| `MAP_LIT` | | | key/value types | | entries |
| `MAP_ENTRY` | | | | | key, value |
| `EMPTY_COLLECTION` | | | collection type | | |
| `LIST_INDEX` | | | element type | | collection, index |
| `BINARY` | | | result type | operator | left, right |
| `UNARY` | | | result type | operator | operand |
| `IDENT` | identifier | | | | |
| `INT_LIT` | | digits | | | |
| `TEXT_LIT` | | content | | | |
| `BOOL_LIT` | | `true`/`false` | | | |

Absent attributes are always the empty Text `text{}`; there is no null.

## Accessors

Defined in `compiler/selfhost/parser/parser_state.suru`:

- Construction: `node_new(kind, name, value, node_type, op, line, column)`
- Reading: `node_kind`, `node_name`, `node_value`, `node_type`, `node_op`,
  `node_line`, `node_column`
- Children: `node_count`, `node_child(id, index)`, `node_children(id)`,
  `node_add_child(parent, child)`
- Sizing/validation: `node_count_total`, `node_is_valid_kind`,
  `node_validate(id)`, `ast_validate`

## Invariants

1. Every node kind is one of the documented kinds.
2. Node ids are unique and within `0 .. node_count_total - 1`.
3. All parallel arrays have equal length.
4. Every child id exists and is not the node itself.
5. Child lists are acyclic and registered for every node.
6. Source positions are nonnegative.
7. `ast_validate` rejects malformed arenas before semantic analysis.

## Alternatives considered

- **Open attribute map per node**: rejected; composite keys and loss of typed
  Int arrays.
- **One `Map of Text to Text` per node**: rejected; every numeric field would
  need text parsing and the AST dump would depend on map ordering.
- **Typed tagged nodes**: not expressible without user-defined types; deferred
  until SURU gains structures.

The fixed schema keeps the representation deterministic and expressible with
0.8's collection types.
