# Automatic Lifetime Verification (0.16)

Status: 0.16.0 expanded slice/prototype; no manual lifetime annotations.

## Implemented analysis

Uses variable scope, function frame, control-flow, globals, temporaries and
supported calls with 0.14 ownership states + 0.15/0.16 storage provenance.
Bounded local lists live in the owning function frame; cleanup is deterministic
frame-scoped/no-op stack release. Creation/use/final-use/escape/destruction
rules enforced for Int/Bool lists across supported branches/loops/early
returns (frame storage remains valid for function lifetime; escapes rejected).
Bounded static scalar globals live program lifetime with deterministic entry
initialization; use-before-init, init ordering/duplicates, non-scalar globals,
immutable stores and non-entry init rejected. Failure path bounded `show`/ops
exit deterministically; no heap allocations. Unknown provenance or incomplete
analysis fails closed.

## Control-flow/escape coverage

C `ir_bounded_verify` and SURU escapes/lifetimes enforce scalar/global rules
and local list non-escape across supported if/else/loops/early exits; tests
cover branch/loop list mutation, early/return escape rejection, global order
violation, global ref rejection, immutable semantic rejection, capacity/frame
limits. Shared rejection class parity C/SURU for escape/unsupported/order/ref;
structured SURU diagnostics mode and OOM class.

## Deferred/partial

Region-boundary and child/parent collection lifetime side-metadata fixtures,
full interprocedural borrow/lifetime proof, collection parameter borrowing,
static bounded Text, nested collections and general lifetime inference beyond
supported slice remain deferred/documented; region source interface is out of
scope. `verification-oom` C recovery class vs SURU controlled structured
failure remains a difference in recovery model, not acceptance result.
