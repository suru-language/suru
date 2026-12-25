# Stack Storage (0.16)

Status: 0.16.0 unified bounded stack configuration; stack slice extended to
List of Bool.

## Model/implementation

Local bounded List of Int/Bool are LLVM entry-block stack arrays
`i64[cap+2]` (len, cap, data elements i64; Bool canonical 0/1 zext/trunc).
Capacity policy `max(8, literal count)`/empty 8; frame bytes `(cap+2)*8` per
local list summed with overflow checks. Stack storage is owned by function
frame; no heap; `collection.detach/release` verified no-op on stack lists;
cleanup deterministic with frame; escape (return/global/other slot/nested/
call) rejected, so stack storage never outlives frame.

## Configuration (unified 0.15 inconsistency)

- Default: 1,048,576 bytes (1 MiB) for current supported targets.
- Authoritative override: CLI `--bounded-stack-limit=<bytes>` on C
  `suru build/run` and selfhost driver `--emit=llvm --bounded`; decimal digits
  only, range 1..1,073,741,824; overflow/invalid rejected
  `invalid-stack-limit` both pipelines; flag without `--bounded` rejected.
- Frame bytes > limit => `stack-limit-exceeded`; exactly equal accepted.
  C-only env `SURU_BOUNDED_STACK_LIMIT_BYTES` removed to eliminate divergence.
- Same configured limit drives C and SURU verifiers/backends; runtime OS stack
  limits remain platform-specific resource limits (documented, not fully
  compiler-proven for recursion).

## Tests

`bounded_programs` verifies exact limit 160 accepted both C/SURU for
`list_slice` (two cap-8 lists, 160B), limit 159 rejected
`stack-limit-exceeded` both, numeric invalid 0/abc rejected both; Bool list
same frame accounting; allocation wrappers/nm audits no heap/legacy symbols.
