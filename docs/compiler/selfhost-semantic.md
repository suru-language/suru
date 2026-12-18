# SURU 0.8 Self-Hosted Semantic Analyzer

Location: `compiler/selfhost/semantic/`

| File | Role |
|------|------|
| `types.suru` | Canonical type spellings (`Int`, `List of T`, `Map of K to V`, ...) and type queries |
| `error_state.suru` | Shared first-error state used by the module loader and the analyzer (`sem_failed`, `sem_error_class`) |
| `modules.suru` | `use`/`share` module registry, dependency loading, reference qualification, merged-program assembly |
| `scopes.suru` | Scope stack, symbol table, global hoisting |
| `semantic.suru` | Declaration/statement/function checks, signature table, return-path analysis |
| `analyzer.suru` | Expression typing, builtin call typing, canonical reference records |
| `driver.suru` | Reads the corpus, registers modules, prints canonical semantic records |

The prototype is compiled by the current SURU compiler from
`compiler/selfhost/units.semantic.manifest` (lexer + parser library + the
shared error state and six semantic units). It reuses the self-hosted lexer
and parser to build ASTs. `modules.suru` is also compiled on its own by the
IR prototype (see `selfhost-ir.md`), which is why the error state lives in
its own unit.

## Module model

Modules are never discovered by enumerating the filesystem. The driver builds a
registry (`stem -> path`) from the corpus it is about to analyze, then
`resolve_modules` follows each file's `use` lines through that registry. A
missing stem, an import cycle, or a parse failure inside an imported module all
surface as `SEMERR parse` in the canonical output, matching the C analyzer,
which prints the same class when `modules_load_program` returns NULL.

Resolution then:

1. Qualifies a non-entry module's top-level declarations as `stem.name`.
2. Rewrites references: own declarations of a non-entry module become
   `stem.name`, imported shared names become `dep.name`, and the entry module
   keeps its own names bare.
3. Assembles one merged `PROGRAM` node (dependencies first, functions then body)
   so imported functions and their parameter references appear in the output
   exactly as in the C analyzer's merged program.

## Canonical records

Both analyzers print:

```
FILE <path>
REF <kind> <name> <identity> <type> <line> <column>
SEMERR <class>
```

`kind` is `global-hold`, `global-vary`, `local-hold`, or `local-vary`;
`identity` is the stable scope path (for example `$.name` for a global,
`$/f.mod.fn.param` for a parameter, `$/eachL:C.name` for a loop variable).
Error classes are shared with the C reference so wording differences cannot mask
behavioral differences.

## Differential testing

`tests/selfhost/c_semantic_dump.c` prints the C analyzer's canonical records.
`scripts/check-selfhost-semantic.sh` builds the SURU analyzer from
`compiler/selfhost/units.semantic.manifest` and compares stdout byte-for-byte
over `tests/selfhost/semantic_corpus.txt`. The corpus includes the examples, the
valid and invalid program fixtures, the runtime-error fixtures, the dedicated
selfhost fixtures, the module fixture pairs (`module_lib.suru` + `modules_use_share.suru`,
`module_counter.suru` + `modules_counter.suru`, `module_typed.suru` +
`modules_badarg.suru`/`modules_arity.suru`), and module error cases (an import
cycle and a missing module).

Current result: byte-identical records for the whole corpus, including module
resolution.

## Limitations

- Modules resolve against the corpus-supplied registry, not the importing
  file's directory; porting the real directory-relative loader is future work.
- The analyzer stops at the first error.
- The analyzer is a prototype and does not replace the C frontend.
