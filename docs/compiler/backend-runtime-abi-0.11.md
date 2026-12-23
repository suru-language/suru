# SURU Backend Runtime ABI (0.11)

Status: complete (0.11). The emitted LLVM IR calls the existing C runtime
(`runtime/suru_runtime.h`) through a fixed ABI, exactly as the C backend does.
Implemented in `compiler/selfhost/backend/llvm/runtime_abi.suru` and the
instruction emitters.

## 1. Process lifecycle and main wrapper

The IR entry function `_suru_entry` becomes LLVM `main`:

```
define i32 @main(i32 %arg0, ptr %arg1) {
entry:
  call void @suru_runtime_init()
  call void @suru_runtime_set_args(i32 %arg0, ptr %arg1)
  ...
  call void @suru_runtime_shutdown()
  ret i32 0
}
```

Other IR functions map by name with the mapped signature
(`backend-type-mapping-0.11.md`).

## 2. Allocation and deallocation responsibilities

- Constructors (`suru_text_from_cstr`, `suru_list_*`, `suru_set_*`,
  `suru_map_*`) return owned references (refcount 1).
- Accessors (`suru_list_at_*`, `suru_set_at_*`, `suru_map_get`,
  `suru_text_at`, ...) return owned references (increment).
- The generated code calls `suru_release` exactly once per owned reference
  consumed by an instruction; `suru_retain` before storing/calling when a
  reference must be shared.
- `suru_prepare_mutation(ptr*)` copies-on-write a slot before mutation.
- A backend optimization must not change lifetime or ownership behavior.
- Ownership mirrors `backend.c` instruction for instruction (see
  `backend-differential-testing-0.11.md` for the native differential and leak
  gates); `SURU_RUNTIME_LEAK_CHECK=1` reports any live allocation at shutdown.

## 3. Runtime function signatures (emitted declarations)

Scalar/ref split for keys/values: a logical `key` of type `K` becomes
`(i64 key_i, i8* key_s)`: reference kinds → `key_s = ptr, key_i = 0`; scalars →
`key_i = value (Bool zext to i64), key_s = null`. Same for value pairs.

The full declaration set is ported verbatim from `backend.c` §module section;
it includes the `suru_*` family listed in `backend-architecture-0.11.md`
(show, length, at, append/replace/remove, set add/discard/contains/algebra,
text from/join/of/at/gather/read/byte_length/char_at_byte/advance, map
empty/contains/get/insert/replace/remove/key_at/sorted_keys, args, fail_with,
file_exists, global_uninitialized, retain/release, prepare_mutation,
runtime_init/shutdown/set_args, equal_ref) plus `strcmp`.

## 4. Diagnostics (srcfile / line)

Runtime diagnostics take `(const char* file, long long line)`. SIR 1 carries no
source lines, so the backend passes line constant `0` and a `@srcfile` global
string (the SIR `source` path, empty if absent), matching the C SIR path and
the `:LINE:`-normalized differential.

## 5. Function-call boundaries

- Argument evaluation order: left to right (the verifier guarantees operands
  are already materialized temps; inline immediates are materialized at the
  point of use, matching `a_operand`).
- Collection parameters own their references: retain each collection argument
  before the call and release the caller's temp afterwards (scalar args are
  untouched).
- Statement-level calls (no `dest`) emit a call and discard the result;
  value calls bind the result to a temp of the callee return type.

## 6. Global init guard

```
@gready = load i1, ptr @g_init_<name>
@gnot = xor i1 %gready, true
br i1 %gnot, label %gufail, label %guok
gufail:
  call void @suru_global_uninitialized(i8* getelementptr(...@g_<name>.str...),
                                      i8* @srcfile, i64 0)
  unreachable
guok:
  ...
```
