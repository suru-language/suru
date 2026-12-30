# Map and Set Lifetimes - Version 0.20

Status: implemented slice. Lifetime and frame-accounting rules for bounded
primitive Map/Set in strict `--bounded` mode.

## Frame accounting (C and SURU parity)

| Construct | Charge | Notes |
|---|---|---|
| `map.make` (`map{...}` / typed empty) | `16 + max(8,pairs)*16` | Map header + dense key/value pairs |
| `set.make` (`set{...}` / typed empty) | `16 + max(8,count)*8` | Set header + dense elements |
| `set.union` | `16 + (capA+capB)*8` | overflow > 1,048,576 -> `invalid-capacity` |
| `set.intersection` | `16 + min(capA,capB)*8` | |
| `set.difference` | `16 + capA*8` | |
| `set.sorted` | `16 + capA*8` | bounded List result |
| `collection.len`, lookups, equality, mutations | 0 | operate on existing storage |

All arithmetic is overflow-checked; a charge above the 1 MiB default stack
limit (or the `--bounded-stack-limit` value) rejects `stack-limit-exceeded`.
Exact boundaries verified in harness section 17: `map_literal` 144/143,
`set_literal` 80/79, `set_algebra` 464/463, `set_sorted` 320/319, `set_eq`
400/399 (accepted at the first value, rejected with one byte less on both C
and SURU pipelines).

## Value lifetimes

- Values live only inside the creating function's frame; no Map/Set value
  escapes a function (return rejects `storage-escape`, parameter rejects
  `bounded-unsupported`).
- Slots store the identity state; loads read it. A load from a slot whose
  state is absent or maybe rejects `unknown-storage` in strict validation
  (`text-lifetime-conflict` is reserved for the 0.18/0.19 Text/List paths).
  CFG joins mark one-sided presence as maybe and clear the identity, so
  loop-carried or conditional identities fail closed until a single identity
  is established on all reachable paths.
- Iteration snapshots (`$each_snapshot$…`) alias the same identity for the
  read-only loop body and are released at loop exit; the freeze is OR-merged
  across joins, so a snapshot active on any reachable path still forbids
  mutation.

## Verifier phases

Both verifiers run a compute-only forgiving fixpoint (`bnd_b_strict=false`
in SURU, `strict=0` in C) followed by one strict validation pass over the
converged reachable block states. Non-convergence and allocation failure fail
closed (`verification-oom` for allocations, `verification-oom`/bounded
failure for non-convergence depending on the path). The SURU verifier
exposes structured class output with `--diagnostics=structured`
(`verify_failure class=<class>`), used by the harness parity checks.
