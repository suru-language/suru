# SURU 0.8 - Feature Matrix

Labels: **Implemented** - **Partial** - **Designed** - **Deferred**

## Implemented

| Feature | Syntax | Notes |
|---------|--------|-------|
| Module declarations | `use <stem>` | Before any other statement; single file-stem names |
| Shared declarations | `share weave`, `share hold`, `share vary` | Exported from the module |
| Qualified references | `module.name` | Calls, invokes, and expressions |
| Private by default | (no marker) | Non-shared declarations are module-private |
| Module loading | `use` | Dependency post-order; each module runs once |
| Cycle detection | `use` | `circular module import involving '<stem>'` |
| Determinism | `use` | Discovery follows source order of `use` lines |
| Single-file compatibility | - | Programs without `use` behave exactly as before |

## Partial

| Feature | Status |
|---------|--------|
| Self-hosted semantic analysis | Prototype matches the C analyzer, including `use`/`share` module resolution over a corpus-supplied registry (no filesystem enumeration) |
| Self-hosted parser | 0.8 grammar (`use`, `share`, dotted names) covered; stops at first error |
| Self-hosted IR construction | Prototype emits byte-identical canonical IR to `suru ir` over all 53 valid corpus programs, including module resolution, entry-first global slots, and scope-exact ownership releases |

## Deferred

- Package registries, remote and versioned dependencies
- Cyclic imports
- Explicit `private` visibility
- Dotted path module names (`use a.b`)
- Self-hosted IR verification, optimization, and the semantic-to-IR handoff

## Rules summary

- A module is a `.suru` file; its name is the file stem and must be unique.
- `use` must come before code; duplicate imports and missing modules are errors.
- Imported names are always qualified and must be imported directly (no
  transitive visibility).
- `share` exports a top-level function or global; everything else is private.
- Imported module top-level statements run once, dependencies first.
