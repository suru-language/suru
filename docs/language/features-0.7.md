# SURU 0.7 - Feature Matrix

Labels: **Implemented** - **Partial** - **Designed** - **Deferred**

## Implemented

| Feature | Syntax | Notes |
|---------|--------|-------|
| Shared global storage | top-level `hold`/`vary` | One storage per binding across calls |
| Global collection mutation | `invoke append using g, x` | Lists, maps, sets, nested, COW |
| Immutable global | `hold` | Assignment is a compile error |
| Init-before-use trap | - | Defined runtime error naming the global |
| Text iteration | `repeat each c in t` | One code point per step, O(n) |
| O(1) Text length | `invoke length using t` | Cached at construction |
| Self-hosted parser | `compiler/selfhost/parser` | Full 0.6 grammar, differential-tested |
| Reproducible unit build | `scripts/build-selfhost.sh` | Manifest order, duplicate checks |

## Partial

| Feature | Status |
|---------|--------|
| Parser diagnostics | Classified errors with line/column; no recovery past the first error |
| Text scaling evidence | Wall-clock harness; no internal operation counter |

## Deferred

- Modules/import syntax (design only, `modules-design-0.7.md`)
- Sorted views of map values
- Self-hosted semantic analysis, IR, optimization, driver
- Concurrency, generics, user-defined types, package tooling

## Rules summary

- Globals are shared program-wide; `hold` globals are read-only.
- `repeat each` over Text yields code points as Text, O(n) total.
- Text `length` is O(1).
- No reserved words were added in 0.7.
