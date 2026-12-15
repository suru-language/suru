# SURU 0.7 Module and Source Organization

Status: **Design only.** 0.7 combines self-hosted compiler units with
`scripts/build-selfhost.sh` and a manifest. No import syntax ships.

## 1. Source-unit manifest

`compiler/selfhost/units.manifest` lists units in compilation order; parser-only
builds use `compiler/selfhost/units.parser.manifest`. The build script:

1. Reads the manifest line by line.
2. Skips blank lines and `#` comments.
3. Rejects absolute paths and `..` segments.
4. Rejects a file listed twice.
5. Requires each file to exist.
6. Rejects duplicate top-level `weave` declarations across units.
7. Concatenates deterministically with a unit boundary comment.
8. Verifies a second concatenation is byte-identical.
9. Compiles the combined unit with the current compiler.

Same manifest + same sources => byte-identical combined source. Filesystem
enumeration order is never used.

## 2. Why not imports in 0.7

The prototype needs only shared functions and constants. A full import system
would require name resolution across files, visibility, cycle detection,
diagnostics with multiple files, and driver changes before the parser itself is
proven. 0.7 keeps the language surface frozen and treats the manifest as an
implementation detail of the build.

## 3. Minimum module design (for a later release)

- Module identity: normalized repo-relative path without `.suru`.
- Explicit declaration only, proposed `use <dotted.name>` before other
  statements; no implicit sibling imports and no text include.
- Private declarations by default; an explicit export modifier is undecided.
- Qualified access unless an unqualified import is explicitly requested.
- Duplicate exported names in one module are errors; ambiguous unqualified
  imports are errors.
- Import cycles are rejected with every module in the cycle named.
- Dependency-order compilation, each module once per build.
- Diagnostics carry module identity, line, and column.
- Linking once per module object plus the runtime; the entry module's top-level
  statements remain the program entry.

## 4. Deferred

Package registries, versioned dependencies, conditional compilation, cyclic
imports, and module-level initialization order beyond dependency order.
