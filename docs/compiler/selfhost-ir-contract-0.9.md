# SURU 0.9 Self-Hosted Semantic-to-IR Handoff

Status: implemented (M3). Applies to the SURU-written front end
(`compiler/selfhost/`). The C reference pipeline is unchanged.

## 1. Why a store

Before M3 the SURU IR prototype re-derived types and storage classes from the
AST: `infer_type` (ir_lower.suru) recomputed literal/binary/builtin/collection
types syntactically, and identifier lowering guessed between parameter, local,
and global tables. That duplicated the analyzer and could disagree with it.

M3 introduces one authoritative store, populated during analysis and read by
lowering. Lowering no longer re-analyzes expressions.

## 2. Units and order

`compiler/selfhost/semantic/results.suru` sits between `error_state.suru` and
`modules.suru` in both the semantic and IR manifests. The IR manifest now also
includes `scopes.suru`, `semantic.suru`, and `analyzer.suru`, so the IR driver
runs the same analysis as the semantic driver before lowering:

```
lexer -> parser -> modules -> semantic -> results -> IR -> render
```

## 3. Records

All records are keyed by `text_of(node_id)` except the two name-keyed tables.

| Record | Key | Value |
|---|---|---|
| `semr_expr_type` | node id | analyzed type of the expression |
| `semr_ident_storage` | node id | `param` \| `each` \| `local` \| `global` |
| `semr_ident_mutable` | node id | declared mutability of the binding |
| `semr_ident_identity` | node id | stable symbol identity (`<scope-path>.<name>`) |
| `semr_fn_ret` | qualified function name | declared return type (`Nothing` when bare) |
| `semr_global_types` | qualified global name | declared type |
| `semr_global_mutable` | qualified global name | `vary` (true) vs `hold` (false) |
| `semr_global_order` | — | global names in declaration order |

Setters replace an existing key instead of inserting a duplicate: a node may be
typed more than once during checking (for example a `vary` initializer is typed
before hoisting and again in the body scan).

## 4. Populating the store

Analysis populates the store with no change to canonical records:

- `type_of_expr` records the final type of every expression node it types.
- Identifier resolution records storage, mutability, and identity from the
  resolved symbol.
- `check_program` records every function's declared return type and resets the
  store before analysis.
- `hoist_global` registers each program-scope declaration in declaration order.

Symbols now distinguish loop bindings (`each`) from plain bindings so storage
classes are exact. `sym_kind` was previously only ever `binding`/`parameter`.

## 5. Consuming the store

- `infer_type` returns the recorded type first. The syntactic fallback remains
  only for nodes the analyzer did not record, and is not expected in practice.
- Identifier lowering switches on `semr_ident_storage`:
  - `param` -> `load <name>` using the recorded type;
  - `local`/`each` -> `load <name>$<slot>` from the lowering local table;
  - `global` -> `global.load <name>$<slot> (type)`, allocating the slot lazily
    in first-use order and registering its release;
  - unrecorded -> the old table-driven fallback.
- `pre_pass` seeds `ir_global_types` from `semr_global_order` (declaration
  order, which is also the entry-first slot order the C reference produces) and
  `ir_fn_ret` from `semr_fn_ret`.

Slot numbering stays in the IR layer: globals in declaration order, locals from
1000, hidden loop slots from the shared counter.

## 6. Driver contract

The IR driver now runs `check_program` before `lower_program` and reports the
analyzer's class on failure:

| Situation | Output |
|---|---|
| module loading failed | `ERROR parse` |
| semantic analysis failed | `ERROR <class>` (e.g. `ERROR argument_type`) |
| success | canonical IR text |

Corpus mode and `--real` mode share this contract. The C reference rejects the
same programs with a diagnostic on stderr, so the harness compares
accept/reject and the class rather than raw text.

## 7. Parity evidence

- `scripts/check-selfhost-semantic.sh`: 2 checks (canonical records unchanged).
- `scripts/check-selfhost-ir.sh`: 2 checks, byte-identical IR over the 54-entry
  IR corpus.
- `scripts/check-selfhost-real.sh`: 18 checks — real-mode semantic and IR parity
  on valid module graphs, `ERROR parse` for loader failures, and
  `ERROR <class>` for semantic failures.
- `ctest`: 30/30.
