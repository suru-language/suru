# SURU Compiler Architecture

This document describes the internal design of the SURU bootstrap compiler
(C11). It grows with each milestone.

## Pipeline

```
.suru source
   |
   v
[source]   compiler/src/source    (file reading)  -- handled inside lexer for 0.1
   v
lexer      compiler/src/lexer     tokens + locations + text/note literals
   v
parser     compiler/src/parser    recursive descent, precedence per spec
   v
AST        compiler/src/ast       single tagged-node struct, arena-free (malloc)
   v
semantic   compiler/src/semantic  scoped symbol tables, types, entry point
   v
IR         compiler/src/ir        SURU-owned text IR (see docs/compiler/ir.md)
   |         + verifier (before optimizer and before codegen)
   v
optimizer  compiler/src/optimizer -O0 (none) / -O1 conservative passes
   |                                (see docs/compiler/optimizer.md)
   v
backend    compiler/src/backend   LLVM 21 C API -> native object (PIC)
   |
   v
link       system C compiler (cc) with runtime/libsuru-runtime.a
   |
   v
native executable (Linux x86-64)
```

## Design rules

1. **The IR is SURU-owned.** LLVM types/APIs never appear outside
   `compiler/src/backend/`. Another backend can be added by implementing
   `backend.h` against the same IR.
2. **Tokens carry ownership.** `TOK_IDENT`/`TOK_TEXT` strings are heap-owned
   by the token until detached into the AST; `token_free` releases them.
   The parser detaches text strings into AST nodes before advancing.
3. **Semantic analysis owns all type truth.** Types are Int/Text/Bool;
   the lowering re-derives types from its own variable map, keeping the IR
   typed independently.
4. **The runtime is separate.** Generated code calls only
   `suru_show_int/_text/_bool` (declared in `backend.h`, defined in
   `runtime/suru_runtime.c`).

## Key implementation notes

- Multi-word operators (`divided by`, `differs from`, ...) are matched from
  separate word tokens with one-token lookahead in the parser.
- IR lowering uniquifies variable names per scope (`x$0`, `x$1`, ...) so
  shadowing works with flat slot names; blocks are referenced by index, not
  pointer, because the block array is realloc'd during lowering.
- The LLVM target machine uses PIC + default triple so emitted objects link
  into the system default (PIE) executables.

## 0.5 additions

- `SuruType` is an interned recursive type handle (`compiler/include/suru/types.h`),
  replacing the flat 0.4 enum; scalars are canonical singletons and
  `List`/`Set`/`Map` nest arbitrarily.
- Runtime values are tagged (`Int`, `Bool` immediate; `Text`, `List`, `Map`,
  `Set` reference-counted). Containers retain/release reference children.
- Text is a refcounted object; literals are materialized at evaluation time.
- `repeat each` iterates List elements, Map keys, and Set elements from a
  retained snapshot.

## 0.16 additions

- Bounded verifier extended for List of Bool and static Int/Bool globals with
  element/type/init-order/immutability/escape checks in C `bounded.c` and SURU
  `storage/lifetimes/regions/escapes`; unified CLI stack limit
  (`--bounded-stack-limit`), structured SURU diagnostics and
  `verification-oom` mode; C/SURU rejection class parity tests.
- C and SURU LLVM backends lower bounded Bool lists and direct static scalar
  globals with no legacy runtime/global-guard calls; legacy LLVM output
  unchanged.

## 0.15 additions

- Bounded mode side metadata (`IrModule.bounded_mode`, SURU snapshot globals)
  activates C `compiler/src/ir/bounded.c` and SURU
  `compiler/selfhost/ownership/{storage,lifetimes,regions,escapes}.suru`
  verification after 0.14 ownership checks.
- First bounded slice validates scalar Int/Bool + local stack fixed-capacity
  List of Int, stack frame accounting, escape/unsupported rejection; C and
  SURU LLVM backends lower bounded list operations to bounded runtime calls/
  stack buffers; legacy path unchanged and SIR 1 unchanged.
- C ownership verifier uses checked allocation wrappers with deterministic
  failure injection (`verification-oom`); SURU verifier fails controlled
  non-zero under injected allocation failure.

## 0.14 additions

- Ownership verification is a required compiler stage after structural/type
  checks in both pipelines: SURU units under `compiler/selfhost/ownership/`
  called from `verify_function`, and C parity pass
  `compiler/src/ir/ownership.c` called from `ir_verify`. Both consume existing
  IR operations (no SIR 1 changes).
- Analysis states: uninitialized/owned/borrowed/shared/transferred/released/
  invalid/unknown; reference loads retain, stores transfer, calls consume
  caller temps and transfer owned callee copies, returns transfer owned
  values, mutators require detached unique targets, exits require cleanup,
  and entry releases globals. CFG joins and loop fixed points use the lattice
  documented in `docs/safety/ownership-model-0.14.md`.
- Compiler-internal borrowed parameter/return contract overlays exist for
  fixtures/future analysis; default ABI remains owned-in/owned-out.
- Optimizer releases reference temps whose only consumer is folded away
  (store into hidden slot + release) so re-verification preserves ownership.
- Backend emission requires verified IR; optimization output is re-verified.

## 0.4 additions

- Collections are reference-counted with copy-on-write mutation. The compiler
  emits retain on collection loads, consumes ownership on stores/returns,
  releases collection slots at scope/loop/return boundaries, and calls
  `suru_prepare_mutation` before every mutation.
- `IR_COLLECTION_RELEASE` and `IR_COLLECTION_DETACH` make ownership explicit
  in the IR; the verifier checks collection metadata and the optimizer treats
  every collection/ownership op as side-effecting.
- Maps add `map.make/get/contains/insert/replace/remove` plus scalar
  key/value kinds; the runtime uses FNV-1a hashing with open addressing and
  preserves insertion order for display.

## 0.3 additions

- Lists are opaque pointers to runtime `SuruList` values. IR carries the list
  element type in its type metadata; the backend builds element arrays on the
  stack (allocated in the entry block to survive loops) and calls the runtime
  constructors/accessors.
- `repeat each` lowers to explicit blocks: preheader (collection + length
  evaluated once), condition (`index < length`), body, step (index increment),
  exit. The loop context distinguishes `leave` (exit) from `skip` (step).
- The verifier now checks SSA uniqueness, dominator-based use validity, list
  operand/element types, and call argument types.

## 0.2 additions

- Function signatures (params/return types) are hoisted before body
  validation; calls are checked for exact arity and argument types.
- The IR entry function `_suru_entry` carries the top-level statements and
  becomes the native `main` symbol in the backend.
- Loop lowering produces condition/body/exit blocks with a back-edge;
  `leave`/`skip` become branches to the exit/condition block.
- The optimizer runs only after verification and its output is re-verified.

## Milestone status

See `AGENTS.md` in the repository root for the live milestone table.
