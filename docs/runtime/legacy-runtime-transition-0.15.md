# Legacy Runtime Transition (0.15)

Status: 0.15.0 transitional compatibility policy.

## Categorization

| Feature/area | 0.15 model |
|---|---|
| Local fixed-capacity List of Int (`--bounded` slice) | Bounded implementation (stack storage, bounded runtime) |
| Caller-supplied region prototype | Bounded runtime C prototype (not yet source-exposed) |
| Static/stack storage documentation | Static documented/deferred source; stack implemented for slice |
| Text/Map/Set/other collections/nested/globals/Text literals | Legacy reference-counted runtime on default path; rejected in bounded mode (`bounded-unsupported`) |
| Legacy list/set/map/text/closures/builtins | Legacy RC/COW implementation, default `suru build/run` |
| `runtime_error`/output/argv/file/process | Platform primitives (legacy runtime/platform; bounded platform write/init prototype) |
| 0.14 ownership verification | Preserved; does not imply bounded compliance |

## Compatibility boundary

- Default builds remain legacy RC/COW with unchanged 84-symbol public ABI
  (`runtime/suru_runtime.h`, interface 0.5); all historical tests/baselines
  operate on this path.
- `--bounded` is opt-in strict mode. It links only
  `libsuru-bounded-runtime.a`; generated code avoids legacy runtime symbols;
  any unsupported construct fails verification before emission; runtime never
  falls back to legacy allocator.
- Bounded executables are labelled by build flag/archive; no binary with
  legacy runtime dependency is claimed allocation-free.
- Old 0.4 RC/COW README/decision record remains historical documentation; the
  0.15 ADR establishes migration direction while legacy runtime stays until
  replacements are demonstrated per family.

## Remaining legacy dependencies

C bootstrap compiler, C reference backend (legacy default), legacy runtime
core/platform/bridge, LLVM 21, host libc/linker. Migration is incremental;
only the List of Int vertical slice is bounded in 0.15.
