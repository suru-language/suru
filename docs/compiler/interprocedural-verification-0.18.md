# Interprocedural Verification - Version 0.18

Status: implemented slice. Both the C and SURU bounded verifiers run the same
phases and rules; both are invoked from the existing verification stages
(`ir_verify` after lowering and after optimization; the SURU `verify_module`
called by every driver stage before emission).

## Phases

1. Static per-function pass (existing 0.17 checks plus signature allowances):
   Text parameters/returns allowed; non-Text reference signatures rejected;
   Text-returning calls charge +40 frame bytes; Text parameter release is a
   no-op; Text collections/borrow rules deferred to the CFG pass.
2. Module summary fixpoint for Text-returning functions (see
   `function-lifetime-summaries-0.18.md`).
3. Final CFG validation in module order: Text provenance/lifetime, call
   argument/result rules, returns, borrow-escape (`text-borrow-escape`),
   borrowed-operation restrictions (`text-borrow-invalid`), iteration escape
   (`storage-escape`), maybe-uninitialized loads/analysis conflicts
   (`text-lifetime-conflict`).

## Signature and call rules

- Calls accept scalar or Text parameters/returns; other reference signatures
  remain `bounded-unsupported`.
- Missing callee: `text-summary-unknown` when Text args/result are involved,
  otherwise preserved `bounded-unsupported`.
- Argument provenance is validated for Text parameters; result origins are
  substituted from the callee summary.
- `collection.release`/`detach` of Text is a no-op for compiler-local slots,
  entry globals and Text parameter slots.

## Parity evidence

`scripts/check-bounded-memory.sh` (sections 14-15) compares C and SURU
acceptance and diagnostic classes across all valid/invalid fixtures at
`-O0`/`-O1`, including module-qualified calls, recursion, CFG/loop cases,
`text-return-local`, `text-borrow-escape`, `text-borrow-invalid`,
`text-capacity-unknown`, `text-recursive-summary-unknown` and `verification-oom`
injection. SURU uses `--diagnostics=structured` classes
(`verify_failure class=<cls>`, exit 3) matching C build errors (exit 1).
