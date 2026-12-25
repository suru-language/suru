# Bounded Ownership Verifier (0.16)

Status: 0.16.0.

## Implementation/scope

- C: `compiler/src/ir/bounded.c` (`ir_bounded_verify`) run from `ir_verify`
  when `IrModule.bounded_mode`.
- SURU: `compiler/selfhost/ownership/{storage,lifetimes,regions,escapes}.suru`
  run after `own_verify_function` in `verify_function` when `bounded_mode`.
- Integrated 0.14 ownership verifier retained; meta is compiler-internal (no
  SIR 1 change; bounded SIR input rejected; no SIR 2).

## Expanded 0.16 checks

- Allows local bounded List of Int/Bool (strict element type matching;
  capacity/frame bytes; non-escape) and bounded Int/Bool static globals
  (deterministic declaration-order init in entry before calls/global access;
  init type match; hold immutable store reject; vary mutable scalar store;
  reference/other globals reject; load before init reject).
- Rejects unsupported ops/types, reference params/returns, collection
  calls/escapes, unknown/incomplete provenance; checks capacity/frame
  overflow/limit (configured CLI stack limit shared); scalar functions/
  branches/loops/early exits supported.
- Canonical classes include bounded-unsupported, unknown-storage,
  storage-escape, invalid-capacity, stack-limit-exceeded, invalid-global-init,
  storage-order-violation, invalid-global-store, use-of-uninitialized,
  verification-oom, plus 0.14 ownership classes.
- C fail-closed checked allocation wrappers with injection
  (`SURU_VERIFY_FAIL_ALLOC_AFTER`) => `verification-oom`, freeing partials.
- SURU verifier OOM mode (`SURU_VERIFIER_MODE=1`) emits structured
  `verification-oom` and exits nonzero/no accepted output; default driver
  stage protocol `verify_failure` preserved, structured option
  `--diagnostics=structured` prints `verify_failure class=<cls>`; C detailed
  messages include class/function/line/condition; parity tests compare
  escape/unsupported/globals class results.
- No silent continuation after incomplete analysis; incomplete/unknown fails
  closed.

## Tests/limitations

`bounded_programs` C OOM loop fail-after 0..10 `verification-oom`; SURU OOM
mode structured class/no output; rejection parity C/SURU classes for
escape/unsupported/global-order/global-ref; valid Bool/global/Int programs
accepted; existing ownership fixtures/selfhost verify green. Detailed
diagnostic field parity is partial (C contains location/condition text; SURU
structured line class plus verifier state names), and full region/child
side-metadata fixture corpus remains deferred/prototype; SURU OOM is
terminating controlled failure, not recoverable class API.
