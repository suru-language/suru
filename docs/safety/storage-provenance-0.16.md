# Storage Provenance (0.16)

Status: 0.16.0. Compiler-internal provenance model (no SIR 1 change/source
syntax).

## Classes

legacy, static, stack, fixed-capacity, region, unknown. Bounded mode requires
proven managed references/globals in supported subset to have bounded
provenance; unknown/incomplete provenance fails closed.

## 0.16 propagation/results

- Local List of Int/Bool: stack + fixed-capacity, element size 8/align 8,
  capacity `max(8,N)`/empty 8, frame bytes `(cap+2)*8`, checked frame
  arithmetic/limit; created via literal/empty, assigned once to local slot;
  mutations/at/len/cleanup within frame; no escape.
- Bounded Int/Bool globals: static provenance; direct LLVM global storage
  (Int 8B align8, Bool 1B align1); initializer scalar type match and
  deterministic declaration-order initialization in `_suru_entry` entry block
  before any call/global read/store; immutable hold/vary mutable rules;
  reference/other global types rejected.
- Value creation/assignment/reassignment/local slots/temporaries/branches/
  loops/early exits/cleanup/supported scalar calls analyzed; scalar function
  params/returns allowed only; collection params/returns rejected pending
  future verified borrowing.
- C `ir_bounded_verify` and SURU storage/lifetimes/escapes modules implement
  classification/capacity checks; source/structured fixtures verify class
  parity and rejection.

## Deferred/partial

Regions remain C prototype + compiler-side vocabulary helpers (not source
values); static Text/collections, nested/child provenance propagation, and
full side-metadata lifetime fixture corpus remain deferred/prototype.
