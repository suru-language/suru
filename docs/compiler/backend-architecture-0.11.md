# SURU Backend Architecture (0.11)

Status: complete (0.11). The 0.11.0 milestone adds a **SURU-written LLVM IR
code generator** that consumes verified SIR 1 and emits LLVM textual IR,
replacing the code-generation responsibility of the C backend (`backend.c`)
for programs built through the new backend, while keeping the C backend as the
reference and fallback.

## 1. Pipeline position

```
SURU SOURCE
   │  (lexer, parser, modules, semantic, IR, verifier, optimizer)  [SURU]
   ▼
SURU IR snapshot (ir_mod_*)
   │  writer.suru
   ▼
SIR 1 (text)
   │  reader.suru -> ir_mod_* (same snapshot)
   ▼
verify_module -> (opt_run level) -> verify_module        [SURU]
   ▼
SURU LLVM backend (backend/llvm/*)  --emit=llvm          [SURU]
   ▼
LLVM IR (.ll, text to stdout)
   │  opt -passes=verify ; llc -relocation-model=pic      [LLVM 21 tools]
   ▼
object file
   │  cc <obj> runtime.a -o exe                            [host C toolchain]
   ▼
native program (links the C runtime)
```

The backend consumes the same `ir_mod_*` snapshot that the verifier and
optimizer use, so `-O0` (as lowered / as read from SIR) and `-O1`
(after `opt_run(1)`) both drive one code generator.

## 2. SIR instruction inventory

Inventory source: `docs/ir/sir-interchange-1.md` §4, the self-hosted verifier
(`verify/verify_types.suru`, `verify_structure.suru`), and the C backend
switch (`compiler/src/backend/backend.c`). Field layout is the SURU record
layout (`ir_model.suru` constructors + `render_instr`); operand keys are the
SIR fields. Classification per spec §6: **I** = implemented+tested (target),
**D** = defined diagnostic if unsupported, **- ** = not required by the
supported subset. No instruction is silently ignored.

### Constants, loads, stores
| Opcode | Fields | LLVM lowering (target) | Class |
|---|---|---|---|
| `const.i64` | `dest`, `imm` | `%tN = add i64 0, imm` (or `icmp`-free constant) | I |
| `const.bool` | `dest`, `imm` | `i1 true/false` | I |
| `const.text` | `dest`, `imm` | `@.str` global + `suru_text_from_cstr` call | I |
| `load` | `dest`, `slot` | load from variable alloca (retain if ref) | I |
| `store` | `a`, `slot`, `a_type` | store into alloca (release old ref) | I |

### Arithmetic and logic
| Opcode | Fields | LLVM lowering | Class |
|---|---|---|---|
| `binop` | `dest`, `name`, `a`, `b`, `a_type`, `b_type` | add/sub/mul/sdiv/srem/icmp(gt,lt,ge,le)/and/or; `eq`/`ne`: scalar icmp or `suru_equal_ref` for refs (release operands) | I |
| `unop` | `dest`, `name`, `a` | `not` -> xor i1 1; `minus` -> sub 0 - a | I |

### Calls, show, process
| Opcode | Fields | LLVM lowering | Class |
|---|---|---|---|
| `call` | `dest?`, `name`, `args`, `a_type` | call fn (retain collection args, release after); dest optional (statement call) | I |
| `show` | `a`, `a_type` | dispatch: ref -> show_map/set/text/list; Int->`suru_show_int`; Bool->`suru_show_bool`; release ref | I |
| `args.count` | `dest` | `suru_args_count()` | I |
| `args.arg` | `dest`, `a`, `dest_type`, `a_type` | `suru_arg_text(idx, file, line)` | I |
| `fail_with` | `a`, `b`, `a_type`, `b_type` | `suru_fail_with(code, msg)` (release msg) | I |
| `file.exists` | `dest`, `a` | `suru_file_exists(path)` trunc to i1 | I |

### Collections and text (binary)
| Opcode | Fields | LLVM lowering | Class |
|---|---|---|---|
| `list.at` | `dest`, `a`, `b`, `a_type`, `b_type`, `dest_type` | `suru_list_at_{int,bool,text,ref}` (trunc bool; release list) | I |
| `map.get` | `dest`, `a`, `b`, `a_type`, `b_type`, `dest_type` | `suru_map_get` into scratch out_i/out_s (load, trunc bool; release map+key) | I |
| `map.contains` | `dest`, `a`, `b`, `a_type`, `b_type` | `suru_map_contains` trunc i1 (release key+map) | I |
| `set.contains` | `dest`, `a`, `b`, `a_type`, `b_type` | `suru_set_contains_{int,bool,text,ref}` trunc i1 | I |
| `set.at` | `dest`, `a`, `b`, `a_type`, `b_type`, `dest_type` | `suru_set_at_{int,bool,text,ref}` (trunc bool) | I |
| `set.union/intersection/difference` | `dest`, `a`, `b` | `suru_set_union/intersection/difference` (release a,b) | I |
| `text.at` | `dest`, `a`, `b` | `suru_text_at(t, i, file, line)` | I |
| `text.join` | `dest`, `a`, `b` | `suru_text_join(a, b)` (release a,b) | I |
| `text.char_at_byte` | `dest`, `a`, `b` | `suru_text_char_at_byte(t, off, file, line)` | I |
| `text.advance` | `dest`, `a`, `b` | `suru_text_advance(t, off)` (release a) | I |
| `map.key_at` | `dest`, `a`, `b` | `suru_map_key_at` into scratch out_i/out_s (release map) | I |

### Collections and text (unary)
| Opcode | Fields | LLVM lowering | Class |
|---|---|---|---|
| `collection.len` | `dest`, `a`, `a_type` | `suru_{list,map,set,text}_length` (release a) | I |
| `text.byte_len` | `dest`, `a` | `suru_text_byte_length` (release a) | I |
| `text.gather` | `dest`, `a` | `suru_text_gather(list)` (release a) | I |
| `text.read` | `dest`, `a` | `suru_text_read_file(path, file, line)` (release a) | I |
| `text.of` | `dest`, `a`, `a_type` | Text->join with empty; Bool->`suru_text_of_bool`; Int->`suru_text_of_int` | I |
| `set.sorted` | `dest`, `a` | `suru_set_sorted` (release a) | I |
| `map.sorted_keys` | `dest`, `a` | `suru_map_sorted_keys` (release a) | I |

### Construction and mutation
| Opcode | Fields | LLVM lowering | Class |
|---|---|---|---|
| `list.make` | `dest`, `dest_type`, `args` | entry-array of element values + `suru_list_{int,bool,text,ref_kind}` (release ref args) | I |
| `set.make` | `dest`, `dest_type`, `args` | `suru_set_empty(kind)` + `suru_set_add_{int,bool,text,ref}` (release ref args) | I |
| `map.make` | `dest`, `dest_type`, `args` (K to V pairs) | `suru_map_empty(kk, vk)` + `suru_map_insert` per pair (release ref key/val) | I |
| `list.append` | `slot`, `args`, `a_type` | load slot + `suru_list_append_{int,bool,text,ref}` (release ref value) | I |
| `list.replace` | `slot`, `args` (idx, val) | `suru_list_replace_{int,bool,text,ref}` (release ref value) | I |
| `list.remove` | `slot`, `args` (idx) | `suru_list_remove(list, idx, file, line)` | I |
| `set.add` / `set.discard` | `slot`, `args`, `a_type` | `suru_set_add_{...}` / `suru_set_discard_{...}` (release ref value) | I |
| `map.insert` / `map.replace` | `slot`, `args` (key, val) | `suru_map_insert` / `suru_map_replace` (release ref key/val) | I |
| `map.remove` | `slot`, `args` (key) | `suru_map_remove` (release ref key) | I |
| `collection.detach` | `slot`, `ty` | `suru_prepare_mutation(&slot)` | I |
| `collection.release` | `slot`, `ty` | load slot, `suru_release`, store null | I |

### Globals
| Opcode | Fields | LLVM lowering | Class |
|---|---|---|---|
| `global.load` | `dest`, `slot`, `dest_type` | load `@g_<name>` after init guard (retain ref) | I |
| `global.init` | `a`, `slot` | store + set `@g_init_<name>` true (release old ref) | I |
| `global.store` | `a`, `slot` | guard + store (release old ref); requires mutable | I |

### Control flow
| Opcode | Fields | LLVM lowering | Class |
|---|---|---|---|
| `br` | `label` | `br label %L` | I |
| `br_cond` | `a`, `l1`, `l2` | `br i1 a, label %l1, label %l2` | I |
| `ret` | `a?` | `ret <ty> a` / `ret void`; main -> `suru_runtime_shutdown(); ret i32 0` | I |
| `unreachable` | — | `unreachable` | I |

The backend replicates the C backend's semantic contract exactly: allocas for
variables/params, `_suru_entry` → LLVM `main`, internal globals with init
guards, retain/release ownership, and the runtime ABI (see
`backend-runtime-abi-0.11.md`).

## 3. Components

`compiler/selfhost/backend/llvm/` (all SURU, 9 units, 2,246 lines):

| Unit | Responsibility |
|---|---|
| `backend.suru` | module driver: function order, string-table collection, header/decl/const/global/function emission, `emit_llvm` |
| `types.suru` | SURU->LLVM type mapping (`llvm_type_of`), kind constants, reference predicates |
| `writer.suru` | emission state, `llvm_reset`/`llvm_fn_reset`, line/preamble/reg/temp/slot helpers, string table, escaping, global-name resolution (`llvm_global_name_of`) |
| `runtime_abi.suru` | runtime function declarations, `llvm_rt_call*` text builders, retain/release helpers, `suru_global_uninitialized` guard support |
| `functions.suru` | function signature, entry-block prescan (allocas), parameter stores, block/instruction emission, entry/exit framing |
| `instructions.suru` | per-opcode dispatch; operand/argument materialization; load/store/binop/unop/const/arg emission |
| `misc.suru` | scalar/call/show/text/process/`fail_with`/`global.load|init|store` emission |
| `collections.suru` | list/set/map constructors, element arrays, scalar/ref pairs, mutations, length/read/gather/sorted, detach/release |
| `control_flow.suru` | `br`/`br_cond`/`ret`/`unreachable` and default terminators |

All units are listed in `compiler/selfhost/units.driver.manifest`, so the
bootstrap B0/B1/B2 driver builds them.

## 4. Determinism

Emission is deterministic: declared functions then `_suru_entry`; blocks in
`ir_mod_order`; instructions in list order; the string table is populated in
discovery order (srcfile, then each function/block/instruction in canonical
order); no `Map` iteration. Verified by double-emission `cmp` over the corpus
(`scripts/check-llvm-backend.sh`) and across compiler generations
(`scripts/check-llvm-selfbuild.sh`).

## 5. Global vs local slot resolution

IR slot texts follow the SIR convention: module globals are `name$idx`
(idx < 1000, base name listed in `ir_mod_globals`); function params are plain
names (`arg`, `file`, `level`, ...); locals are `name$idx` with idx >= 1000.
`llvm_global_name_of` resolves a slot to a module global only when it carries
the indexed form; an unindexed slot is always a parameter/local and gets its
own entry-block alloca. This is the same rule as the C backend
(`backend_global_storage` matches the exact slot). An earlier draft treated a
bare slot whose name collided with a module global as that global
(`@g_<name>`); the 0.11 leak fix removed that fallback (`writer.suru`), which
had caused same-named parameters (e.g. `check_arg_def_type`'s `arg`, or a
driver `file` parameter) to overwrite module globals without releasing them.
The regression is covered by `scripts/check-llvm-backend.sh`
(global/param shadowing case).

## 6. Scope of support

All SIR 1 opcodes listed in §2 are implemented; none is silently ignored. A
malformed SIR file is rejected by the SURU reader (`invalid_sir`, exit 1),
unverifiable SIR fails verification (`verify_failure`, exit 3), and a missing
input fails with `cannot-read` (exit 1).
