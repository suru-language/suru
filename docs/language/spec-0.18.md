# SURU Specification - Version 0.18

Status: release 0.18.0. Source syntax/keywords, type semantics, SIR 1, legacy
public runtime ABI 0.5 (84 symbols) and default legacy execution are
unchanged. Bounded Text is an opt-in (`--bounded`) strict slice extension.

## 0.18 delta

- Interprocedural bounded Text borrowing and control-flow lifetime analysis:
  bounded Text parameters are accepted as read-only borrowed descriptors;
  the caller owns the backing bytes and the callee may read, index, iterate,
  compare, show, pass on, derive views from, and return parameter-derived
  views while their backing storage remains valid.
- Bounded Text returns use a conservative borrowed-return model: a return is
  accepted only when its backing bytes are static literal storage or
  caller-owned parameter storage (directly or through nested verified calls).
  Locally constructed `join`/`text_of` buffers, iteration-scoped views and
  unknown provenance are rejected (`text-return-local` / `unknown-storage`).
- Bounded Text functions keep their existing source declarations: no `borrow`,
  `ref`, lifetime annotation or new keyword. A Text parameter is borrowed by
  default in strict mode; no ownership is transferred to the callee.
- Internal bounded Text ABI: Text parameters are passed as borrowed pointers
  to the 40-byte descriptor; a Text-returning bounded function takes a hidden
  trailing caller-provided descriptor pointer and returns `void`; the callee
  copies its result descriptor into caller storage (`suru_bounded_text_copy`).
  The public legacy ABI, IR types/ops and SIR 1 are unchanged.
- CFG-based provenance/lifetime dataflow replaces the 0.17 ordered single-pass
  Text kind analysis: backing-storage origins are `static`, `parameter(i)` and
  local stack; values also carry an iteration-scope tag; joins preserve the
  union of origins and track possibly-uninitialized slots (a load from a
  maybe-uninitialized binding is rejected `text-lifetime-conflict`). Loop
  regions and unreachable predecessors are handled as in the ownership
  verifier; derived views retain their full origin chain.
- Compiler-internal function lifetime summaries: for each Text-returning
  function, the complete set of possible return origins `{static,
  parameter(i)}` is inferred in a deterministic module pass; recursive call
  groups use a finite monotone fixed point with a documented iteration bound
  and fail closed (`text-recursive-summary-unknown`). Unknown/missing callee
  summaries are rejected (`text-summary-unknown`).
- Diagnostics added: `text-borrow-invalid`, `text-return-local`,
  `text-borrow-escape`, `text-lifetime-conflict`, `text-summary-unknown`,
  `text-recursive-summary-unknown` (alongside preserved `unknown-storage`,
  `storage-escape`, `bounded-unsupported`, `text-capacity-unknown`,
  `text-capacity-overflow`, `stack-limit-exceeded`, `verification-oom`).
- C and SURU-written verifiers implement the same rules; both run inside the
  existing `ir_verify` stages (after lowering, after optimization, before
  backend emission). Both backends implement the same borrowed-parameter and
  caller-owned-result ABI. Allocation-free execution, wrappers and legacy
  symbol audits cover the new call paths.

## Supported bounded subset (0.18)

0.17 Text operations plus: borrowed Text parameters (literals, static global
literals, caller stack Text, views, nested call results), parameter-derived
views, static literal returns, parameter-derived returns, nested call chains,
branch/multiple-origin returns, bounded recursion with converging summaries,
cross-module qualified Text calls, CFG branch/loop/leave/skip/early-return
handling for Text bindings. `join` with operands whose maximum byte bound is
statically unknown (a borrowed parameter or call result) is rejected
`text-capacity-unknown` (documented fixed-capacity limitation).

## Rejected / deferred in bounded mode

Text function returns of callee-local stack buffers or iteration-scoped views;
storing borrowed Text in collections or globals; Text collections
(`List`/`Map`/`Set` of Text, `gather`, `sorted`, Text map keys); mutable Text
globals; unbounded `read_text`/process/argv Text; `char_code`/`gather`/`read`
on borrowed Text (`text-borrow-invalid`); dynamic capacity growth; source
regions/capacity/borrow syntax; SIR 2; `fail_with` in bounded mode. Non-Text
reference parameters/returns remain rejected.

## Scope boundaries

Implemented slice, not a formal proof: CFG dataflow uses finite abstract
provenance/scope state (no interprocedural borrow annotations); summaries are
per-module and recomputed at each verification stage; C/platform/LLVM/bootstrap
remain trusted dependencies; no claim of complete memory safety. See
`docs/safety/*-0.18.md`, `docs/compiler/*-0.18.md`,
`docs/runtime/borrowed-text-boundaries-0.18.md` and the final report.
