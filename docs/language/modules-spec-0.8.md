# SURU 0.8 Module and Import Specification

Status: **Implemented** in the C reference compiler (0.8.0-dev).

## 1. Module identity

- A module is a `.suru` source file.
- Its module name is its file stem: `compiler/selfhost/lexer/lexer.suru` is
  the module `lexer`.
- Stems must be unique within a build of source root; two files with the same
  stem are a duplicate module error.
- Dotted path imports are not supported: `use lexer.lexer` is rejected with
  `module names are single file stems in SURU 0.8`.

## 2. Imports

```suru
use token_model
use parser_state
```

- `use` declarations must appear before any other statement (functions may
  follow; `use` after code is an error).
- Importing the same module twice in one file is a duplicate import error.
- A missing module file is an error naming the importer position.
- Import cycles are rejected:
  `circular module import involving 'a' (from b.suru:line:col)`. No partially
  initialized module runs.

## 3. Visibility and qualification

- Declarations are private to their module by default.
- `share` on a top-level `weave` or `hold`/`vary` declaration exports it:

  ```suru
  share weave helper taking n as Int gives Int
      give n plus 1
  finish weave
  ```

- Imported names are always qualified: `token_model.text_has`.
- Referencing a non-imported module, or an unshared name, is an error.
- Within its own module, a declaration is referenced unqualified; the merged
  program qualifies it internally as `<stem>.<name>`.

## 4. Name resolution order

For a locally resolved name, the innermost match wins:

1. Block-local binding (loop variable, arm-local, etc.).
2. Function parameter / function-local binding.
3. Module-level declaration.
4. Imported shared declaration (qualified only).

A local binding shadows a module-level declaration of the same name.

## 5. Compilation model

1. The entry file is opened exactly as given on the command line.
2. Each `use <stem>` resolves to `<dir>/<stem>.suru`, where `<dir>` is the
   directory of the importing file.
3. Modules are parsed once and ordered dependencies-first (post-order).
4. Each module's declarations are qualified, and references are rewritten.
5. Module top-level statements execute in dependency order, then the entry
   module's statements, then its functions.
6. Imported modules run their top-level statements exactly once per program.

## 6. Determinism

- Module discovery follows `use` declarations in source order, never
  filesystem enumeration.
- The same source tree produces the same module order and diagnostics.
- The entry path is preserved verbatim for identity and diagnostics.

## 7. Diagnostics

- `unknown module '<stem>'`
- `module '<stem>' is not imported (add 'use <stem>')`
- `'<name>' is not shared by module '<stem>'`
- `duplicate import of '<stem>'`
- `circular module import involving '<stem>' (from <file>:<line>:<col>)`
- `cannot open module '<stem>' at '<path>'`

## 8. Compatibility

- Single-file programs without `use` behave exactly as before.
- The module system is additive; no mandatory module declarations.
- Top-level executable statements remain the program entry.

## 9. Deferred

- Package registries and remote dependencies.
- Versioned dependencies.
- Cyclic imports.
- Module-level visibility other than `share` (no explicit `private`).
- Dotted path module names.
