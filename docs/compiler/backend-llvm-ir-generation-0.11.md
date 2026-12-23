# SURU LLVM IR Generation (0.11)

Status: complete (0.11). Details of the SURU-written LLVM IR emitter
(`compiler/selfhost/backend/llvm/`). It consumes the verified `ir_mod_*`
snapshot (from lowering or the SIR reader) and writes LLVM textual IR to
stdout. It never calls the C backend.

## 1. Emission pipeline

`emit_llvm` (`backend.suru`) drives one module in fixed order:

1. `llvm_reset` — clear emission state.
2. `llvm_collect_strings` — register the source file path, every `const.text`
   payload, every global name referenced by `global.load|init|store`, the
   empty string for `Text` `text.of`, and inline-immediate text operands, in
   canonical traversal order (functions, blocks in `ir_mod_order`,
   instructions in list order). `llvm_str_index` assigns `@.str.N` on first
   discovery, so the string table is deterministic.
3. `llvm_emit_header` — module header + target triple.
4. `llvm_emit_rt_decls` — declarations of the runtime functions (same ABI as
   `backend.c`, see `backend-runtime-abi-0.11.md`).
5. `llvm_emit_str_consts` — `@.str.N` constants (LLVM C-style escaping).
6. `llvm_emit_globals` — `@g_<name>` and `@g_init_<name>` globals.
7. `llvm_emit_function` for each declared function (`ir_mod_fns`, excluding
   `_suru_entry`), then for `_suru_entry` last (mapped to LLVM `main`).
8. Print every accumulated line (`llvm_lines`) via `show`.

## 2. Per-function structure

`llvm_emit_function` (`functions.suru`):

- resets per-function state (`llvm_fn_reset`: preamble, temps, slots, reg
  counter, `llvm_operand_owned`);
- emits the signature (`llvm_emit_signature`): `_suru_entry` becomes
  `define i32 @main(i32 %arg0, ptr %arg1)`, other functions use mapped types;
- runs `llvm_pre_scan_fn` to register every variable-slot alloca needed by
  parameters, `load`/`store`, `collection.detach|release`, and mutation
  targets, so all allocas are emitted in the entry preamble (loops reuse one
  slot);
- for `_suru_entry`: preamble lines `call void @suru_runtime_init()` and
  `call void @suru_runtime_set_args(i32 %arg0, ptr %arg1)`;
- for each parameter: store `%argN` into its slot (alloca or global storage);
- emits blocks in `ir_mod_order` (entry label `entry:` emitted once at the
  start), instructions in list order via `llvm_emit_instr`
  (`instructions.suru` dispatch), then appends preamble lines at the entry
  block start (`llvm_lines = preamble + header/body lines`).

## 3. Registers, temps and slots

- `llvm_new_reg` yields `%vN` sequentially per function; `llvm_temps` maps each
  IR temp text `%tN` to its SSA register/binding on first use
  (`llvm_temp_reg`/`llvm_bind_temp`; destinations are only bound once).
- `llvm_slot_reg(slot, ty)` returns the storage pointer text for a variable
  slot. Module globals (`name$idx`, idx < 1000, base name in
  `ir_mod_globals`) resolve to `@g_<name>`. Every other slot (parameters with
  plain names, locals with `$1000+`, loop slots) gets a fresh entry-block
  alloca `%vK = alloca <ty>`; pointer allocas are initialized to `null` in the
  preamble so the first release-previous store is safe.
- Global guards: every `global.load` and `global.store` loads
  `@g_init_<name>`, and branches to `gufail<guard>` (calls
  `suru_global_uninitialized(@.str.<name>, @.str.<srcfile>, 0)` and
  `unreachable`) or `guok<guard>`. `global.init` stores the value (releasing
  the previous one) and sets the flag.

## 4. Instruction lowering summary

Each SIR 1 opcode is emitted by the matching unit; the lowering mirrors
`compiler/src/backend/backend.c`:

- `const.*`, `load`/`store`, `binop`/`unop` (reference equality via
  `suru_equal_ref`), `show` dispatch by type — `instructions.suru`,
  `misc.suru`;
- `call` (retain each reference parameter before the call, release the
  caller's temp after; statement calls with no `dest` discard the result),
  `args.count`, `args.arg` (`suru_arg_text`), `fail_with` (release message),
  `file.exists` — `misc.suru`, `instructions.suru`;
- collections/text: constructors (`list.make`, `set.make`, `map.make`),
  accessors, mutations, `collection.detach`/`release`, `text.*`,
  `set.sorted`, `map.sorted_keys`, scalar/ref pair splitting for keys and
  values — `collections.suru`;
- `br`, `br_cond`, `ret`, `unreachable`; `main` return emits
  `call void @suru_runtime_shutdown()` then `ret i32 0`; unterminated blocks
  get the C backend's default terminator (`ret void`, or shutdown + `ret 0`
  for main) — `control_flow.suru`.

Source line constants are always `0` and the source path is the SIR `source`
text (or empty); SIR 1 carries no line numbers, matching the C SIR path and
the `:LINE:`-normalized differential. On unsupported/malformed IR the backend
fails through the driver's error-class contract (`fail_with` exit codes).

## 5. Example

`examples/hello.suru` emits 94 lines at `-O0`:

```
define i32 @main(i32 %arg0, ptr %arg1) {
entry:
  call void @suru_runtime_init()
  call void @suru_runtime_set_args(i32 %arg0, ptr %arg1)
  %v1 = call ptr @suru_text_from_cstr(ptr @.str.1)
  call void @suru_show_text(ptr %v1)
  call void @suru_release(ptr %v1)
  call void @suru_runtime_shutdown()
  ret i32 0
}
```
