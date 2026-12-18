# SURU 0.8 Self-Hosted IR Construction

Location: `compiler/selfhost/ir/`

| File | Role |
|------|------|
| `ir_model.suru` | Block/temp/slot emission state, block-order printing, scope and release stacks |
| `ir_lower.suru` | Expression and statement lowering, builtins, loops, `choose`, ownership releases |
| `driver.suru` | Reads the corpus, resolves modules, parses each file, lowers it, prints canonical IR |

The prototype is compiled by the current SURU compiler from
`compiler/selfhost/units.ir.manifest` (lexer + parser library + the shared
module loader + the three IR units). It reuses the self-hosted lexer, parser,
and module loader to build ASTs, then lowers them into the same canonical IR
text that `suru ir` prints.

## Modules and globals

Top-level `use`/`share` programs are resolved like the C frontend: the
`compiler/selfhost/semantic/modules.suru` loader resolves `use` dependencies
over a corpus-supplied registry, qualifies declarations and references, and
merges the module roots into one program before lowering. The shared error
state lives in `semantic/error_state.suru` so the loader builds without the
full semantic analyzer.

Entry lowering runs first so module-global slots are allocated in declaration
order (matching the C reference's shared global table), while functions still
print first in the dumped IR.

## Emission model

Instructions are appended to named blocks. Blocks print in creation order,
labels are numbered from 1, and temps share the C reference's numbering. Value
kinds (`temp`, `imm`, `var`) are materialized at the point a binop needs them,
matching the C reference's eager/global versus deferred constant/parameter
rules. Globals are allocated lazily at first use, and locals start at slot
1000.

## Ownership releases

Releases are driven by an explicit scope stack rather than ad-hoc emission, so
every exit path releases exactly the slots the C reference does:

- A scope records where its entries begin in a flat, declaration-order release
  list; leaving a scope emits its entries in reverse order and drops them.
- `give` releases every open scope before `ret`; `leave`/`skip` release only the
  scopes opened above the loop body marker.
- Loop constructs declare their hidden `$each_snapshot$N` / `$each_index$N`
  slots in the loop scope and the loop variable in the body scope, so the
  variable is released on the exit path (including Text elements and
  Set/Map-of-Text).
- Function end emits locals reversed then reference parameters reversed;
  entry end adds module-global releases. Unterminated blocks are terminated with
  the same release sequence plus `ret`/`unreachable` as the C reference.

## Differential testing

`scripts/check-selfhost-ir.sh` builds the prototype from
`compiler/selfhost/units.ir.manifest` and compares its stdout byte-for-byte with
`suru ir` over `tests/selfhost/ir_corpus.txt`: every `examples/` program, every
valid `tests/programs/valid/` program, and the dedicated IR fixtures (loops,
`choose`, builtins, mutations, globals, module programs, parameter and
nested-scope release cases, control characters). The `selfhost_ir` CTest runs
the same harness.

Current result: byte-identical IR for all 53 corpus programs, including the
module fixtures.

## Limitations

- The prototype consumes the shared AST node store produced by the self-hosted
  parser; the semantic-to-IR handoff is future work.
- Constructs not yet in the corpus have no dedicated slice; the corpus is the
  contract.
- The prototype does not replace the C frontend.
