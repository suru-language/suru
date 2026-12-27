# Backend Text Return Lowering - Version 0.18

Status: implemented slice. Describes generated code for bounded Text
parameters/returns and compatibility details.

## C backend (`compiler/src/backend/backend.c`)

- Signature building for bounded Text-returning functions uses a trailing
  `ptr` out param and `void` return; the declaration loop and call helper use
  the same type so `fn_type_put` caches agree.
- `gen_function` stores the hidden out param in `FnGen.btext_out` and emits no
  source slot for it; source Text params are stored as ordinary `ptr` slots.
- `IR_RET` in a bounded Text-returning function loads the temp, calls
  `suru_bounded_text_copy(out, v)` and emits `ret void`; non-text/legacy
  returns unchanged.
- `IR_CALL`: reference retain/release is skipped when `be->bounded`;
  Text-returning callees get a caller entry-block descriptor alloca passed as
  the last argument; the call result is bound to that alloca.
- Static/runtime declarations: `suru_bounded_text_copy(ptr, ptr)` added next
  to the other bounded runtime declarations. Strict binaries link only
  `libsuru-bounded-runtime.a`; `nm` audits confirm no legacy
  `suru_runtime_*`/`suru_text_*`/`suru_retain`/`suru_release` symbols.

## SURU backend (`compiler/selfhost/backend/llvm/`)

- `functions.suru`: `llvm_emit_signature` emits `void @name(args..., ptr
  %argN)` for bounded Text returns; `llvm_emit_function` stores the hidden
  register in `llvm_btext_out_reg` (`writer.suru`, reset per function).
- `control_flow.suru`: `llvm_emit_ret` calls
  `llvm_rt_call_void "suru_bounded_text_copy"` with `[out, value]` then emits
  `ret void`.
- `misc.suru`: `llvm_emit_call` skips reference retain/release in bounded
  mode, appends a caller descriptor alloca (`llvm_entry_arr` `{ ptr, i64, i64,
  i64, i64 }` count 1) when the callee's IR return type is Text, calls void
  and binds dest; scalar calls unchanged.
- `runtime_abi.suru`: declares `suru_bounded_text_copy` and adds its
  `ptr, ptr` arg spec.
- Determinism: emitted `.ll` is byte-identical across runs; `opt`/`llc` pass;
  native output equals the C backend for all valid fixtures at `-O0`/`-O1`.
