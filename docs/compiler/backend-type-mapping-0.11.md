# SURU Backend Type Mapping (0.11)

Status: complete (0.11). How each SURU type is represented in the emitted
LLVM IR. This exactly preserves the C backend's mapping (`backend.c`
`llvm_type_of`) as implemented in `compiler/selfhost/backend/llvm/types.suru`.

## 1. Scalar and reference mapping

| SURU type | LLVM type | Notes |
|---|---|---|
| `Int` | `i64` | signed 64-bit; runtime scalar slot |
| `Bool` | `i1` | widened to `i64` (`zext`) at runtime scalar-slot boundaries, truncated (`trunc`) back to `i1` on loads |
| `Text` | `i8*` | reference (runtime object pointer) |
| `List of T` | `i8*` | reference |
| `Map of K to V` | `i8*` | reference |
| `Set of T` | `i8*` | reference |
| `Nothing` | `void` | only function return type / void call |
| nested collections | `i8*` | any reference type is a single pointer |

`i8*` (emitted as opaque `ptr`; LLVM 21 typed pointers are opaque) is used throughout. All reference kinds (Text/List/Map/Set) share `i8*`; the runtime
distinguishes them by `SuruValueKind` (kind constants: Int=1, Text=2, Bool=3,
List=4, Map=5, Set=6).

## 2. Value kinds used by runtime calls

Runtime constructors take a `kind` (`i32`) where the element/key/value kind
must be stated explicitly:

- `suru_list_ref_kind(i32 kind, i64 count, i8** values)` for nested elements.
- `suru_set_empty(i32 kind)`.
- `suru_map_empty(i32 key_kind, i32 value_kind)`.

## 3. Global storage

Each program-scope global slot `name$idx` becomes two internal-linkage LLVM
globals:

- `@g_<name> = internal global <ty> zeroinitializer`
- `@g_init_<name> = internal global i1 false`

The emitted name uses the plain base name after stripping a `$index` suffix
with index < 1000 (`llvm_global_name_of`). Unindexed slot names are function
parameters/locals and never resolve to a module global, even when the plain
name matches a global (e.g. parameter `arg` vs global `arg$169`); locals use
`$1000+` indices and get entry-block allocas. See
`backend-architecture-0.11.md` §5.

Every read of a global emits an init guard: load the flag, if false branch to
a block that calls `suru_global_uninitialized(@g_<name>.str, @srcfile, 0)` and
`unreachable`, else continue. `global.store` additionally requires the global
declared mutable.

## 4. Mutable and immutable storage

- Variables and function parameters: entry-block allocas of the mapped type;
  a reference-type alloca starts as `null` so the first store's
  release-previous is always safe.
- `hold` (immutable) vs `vary` (mutable) are enforced by the front end and IR
  verifier; the backend does not re-check.
- Global mutability is recorded in `ir_mod_global_mutable` and enforced at
  `global.store` (backed by the init guard).

## 5. Ownership in LLVM

Reference-typed values are owned temporaries: constructors/accessors return
owned references, and the generated code calls `suru_release` exactly once per
owned reference at its consumption point (mirroring `backend.c`). Scalar
values (Int/Bool) carry no ownership.
