# SURU 0.6 Modules and Import Design

Status: **Design only. No module or import syntax is implemented in 0.6.**

SURU 0.6 organizes the self-hosted prototypes as separate SURU source units and
combines them into one translation unit for compilation. This document records
why, the constraints, and the minimum design that a later release would need to
implement modules properly.

## 1. Why 0.6 Does Not Implement Modules

The self-hosted lexer and parser prototypes only need to share a small amount of
code: token kinds, token storage helpers, and lexer entry points. SURU supports
top-level declarations and functions in one file, so the prototype build can
concatenate units in a fixed dependency order:

1. `token_model.suru` (token kind names and shared helpers)
2. `lexer.suru` (lexing functions)
3. `parser.suru` (parser functions, when present)
4. `driver.suru` (top-level statements that read fixtures and print results)

`scripts/build-selfhost.sh` performs that concatenation into a temporary file
and invokes the existing compiler. This keeps the C compiler unchanged and does
not introduce import syntax before its design is reviewed.

Limitations of the approach:

- There is one global namespace; names must be unique across units.
- Units cannot be compiled or tested independently.
- Duplicate top-level declarations are a build error with a single-file
  location.
- There is no visibility control beyond the absence of a name.

These limits are acceptable for prototypes and are not acceptable for a
self-hosted compiler, which motivates the design below.

## 2. Minimum Module Design for a Later Release

### 2.1 Source file identity

- A module is identified by its normalized path relative to the compilation
  root, without the `.suru` extension (for example `compiler/selfhost/lexer`).
- The same file reached by two different paths (symlink, `./`, `..`) must
  resolve to one identity.
- Diagnostics print the module identity plus line and column.

### 2.2 Module names and import declarations

- No module declaration is required; the file path is the module name.
- A proposed explicit form, consistent with SURU's English-inspired grammar and
  subject to review: `use <module>` at the top of a file, before other
  statements, where `<module>` is a dotted name such as
  `compiler.selfhost.lexer`.
- Imports must be explicit. There is no implicit import of sibling files and no
  text include.
- An alias form may be considered later; 0.6 does not define one.

### 2.3 Visibility and name resolution

- Top-level declarations are private to their module by default.
- A declaration may be exported with an explicit modifier; the exact word
  (`public`, `shared`) is not decided.
- An import makes only exported names visible, qualified by the module alias
  unless an unqualified import is explicitly requested.
- Local declarations shadow imported names; duplicate local declarations are
  errors, as today.
- Module-level type resolution must resolve collection and function types
  across imported modules before bodies are checked.

### 2.4 Duplicate declarations

- Two exported declarations with the same name in the same module are an
  error.
- Two imported modules exporting the same unqualified name require
  qualification; an ambiguous unqualified use is an error.
- Importing the same module twice is a no-op, not an error.

### 2.5 Import cycles

- Cycles are rejected with a diagnostic naming every module in the cycle.
- Cycles must be detected during dependency resolution, before semantic
  analysis, so no partially checked module is published.
- No implicit cycle breaking is allowed.

### 2.6 Compilation order and dependency validation

- The driver resolves the import graph from the requested entry module.
- Modules are compiled in dependency order, each exactly once per build.
- A missing module, unreadable file, or unresolved exported name is an error
  reported before code generation.
- The dependency validation must be deterministic: the same source tree
  produces the same order and the same first diagnostic.

### 2.7 Diagnostics spanning files

- Every diagnostic carries the originating module identity, line, and column.
- Errors in imported modules are reported even when the entry module is valid
  up to the import.
- The driver reports the import chain that led to an error.

### 2.8 Native linking

- Each module may compile to an object file; the driver links all objects plus
  the runtime once.
- Exported functions keep a stable symbol name derived from module and
  function, or are internalized after linking. The exact mangling is an
  implementation detail, but it must avoid collisions and remain debuggable.
- Entry remains the top-level statements of the requested entry module; no
  `main` function is required in SURU source.

## 3. Impact on Self-Hosting

Modules are not required for the 0.6 lexer/parser prototypes. They become
necessary before a self-hosted compiler can be organized at the scale of the
current C tree. The staged roadmap in
`docs/architecture/self-hosting-roadmap.md` schedules the minimum module
subset before the self-hosted semantic analyzer milestone.

## 4. Deferred

- Package registries and remote dependencies.
- Versioned module resolution.
- Conditional compilation.
- Module-level initialization order beyond dependency order.
- Cyclic imports.
