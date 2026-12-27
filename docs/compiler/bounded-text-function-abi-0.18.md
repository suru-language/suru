# Bounded Text Function ABI - Version 0.18

Status: implemented slice; ADR recorded in
`docs/decisions/2026-12-27_suru-0.18-text-borrowing.md`.

## Conventions

- **Text input**: one LLVM `ptr` argument pointing at a 40-byte
  `SuruBoundedText` descriptor, passed by value as a pointer. The callee treats
  it as read-only borrowed storage; no retain/release is emitted in bounded
  mode. Descriptor alignment is 8 bytes.
- **Text return**: bounded functions whose IR return type is Text emit
  `void` return and take one extra trailing `ptr` argument pointing at a
  caller-allocated 40-byte descriptor. On `IR_RET` with a Text value the
  callee calls `suru_bounded_text_copy(out, value)` (strict, allocation-free:
  validates source, copies descriptor fields, never copies/moves backing
  bytes) and returns `void`. Call sites allocate the out descriptor in the
  caller's entry block (`{ ptr, i64, i64, i64, i64 }`, count 1, align 8) and
  bind the destination temp to that storage.
- Scalar functions/returns and `_suru_entry`/`main` are unchanged. The old
  retain/release logic for reference call arguments is skipped in bounded
  mode.

## Descriptor copy

`runtime/bounded/bounded_text.{c,h}` adds
`suru_bounded_text_try_copy`/`suru_bounded_text_copy`: validates `src`
(`SURU_BND_ERR_INVALID_TEXT` on failure, no destination write on failure),
rejects a null destination (`INVALID_ACCESS`), copies the 40-byte descriptor
(including `capacity`/`kind` metadata) or is a no-op when `dst == src`. It is
an internal bounded-runtime symbol, not part of the legacy 84-symbol ABI.

## Backend parity

- C `backend.c`: bounded Text-returning function declarations use
  `LLVMFunctionType(void, params + [ptr], n+1)`; `gen_function` captures the
  hidden out param; `IR_CALL` allocates `bret` entry array, appends the out
  pointer, calls void, binds the destination; `a_operand` emits bounded static
  descriptors for inlined Text literals.
- SURU `backend/llvm`: `functions.suru` adds the hidden trailing `ptr %argN`
  and `void` return in `llvm_emit_signature`, records `llvm_btext_out_reg`;
  `control_flow.suru` copies and `ret void`; `misc.suru` allocates the caller
  out descriptor with `llvm_entry_arr`, drops reference retain/release and
  binds the result; `runtime_abi.suru` declares `suru_bounded_text_copy`.
- LLVM `opt -passes=verify`, `llc`, and native runs match C vs SURU for all
  valid fixtures at `-O0`/`-O1`; stack-limit accounting charges +40 bytes per
  Text-returning call site (boundary fixture `text_return` 40/39).
