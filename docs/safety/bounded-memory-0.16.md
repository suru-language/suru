# Bounded Memory (0.16)

Status: 0.16.0. 0.15 architecture remains authoritative; 0.16 expands the
strict slice.

## Supported strict subset (allocation-free)

- Scalar Int/Bool code, branches/loops/scalar calls/show Int/Bool.
- Local fixed-capacity `List of Int` and `List of Bool` on bounded stack
  storage: literal/empty construction, length, bounds-checked at,
  capacity-checked append/replace/remove; capacity `max(8,N)`/empty 8;
  elements i64 header `{len,cap}` + i64 data; Bool values canonical 0/1.
- Static bounded Int/Bool globals (`hold` immutable, `vary` mutable):
  deterministic declaration-order init in entry before calls/reads; direct
  LLVM static storage (Int 8B align8, Bool 1B align1); no legacy runtime
  initialization/guard/heap calls; scalar mutation after init allowed.
- Single stack limit config: default 1 MiB; `--bounded-stack-limit=N` CLI in
  C/SURU pipelines; valid 1..1073741824; invalid rejected
  `invalid-stack-limit`; frame bytes `(cap+2)*8` per local list; exceeding
  limit `stack-limit-exceeded`, exact accepted.

## Unsupported/rejected in strict mode

Text/Text literals, Map/Set, List of Text/List/List of List, reference-
containing collections/globals, caller-region values in source, user
capacity/region syntax, fail_with, reference params/returns, collection
escapes (return, global/other slot/nested/call), unknown provenance, invalid
global init/order/immutable store. Legacy 0.14 RC/COW runtime remains default
compatibility path and is not a fallback for strict bounded objects.

## Verification/evidence

C/SURU verifier class parity and structured diagnostics, OOM fail-closed
modes, Bool/global runtime unit tests, C/SURU backend programs with allocation
wrappers and nm audits, sanitizer/runtime tests, historical tests/baselines.
No formal proof; C/platform boundary and OS/libc startup allocations outside
guard are documented separately.
