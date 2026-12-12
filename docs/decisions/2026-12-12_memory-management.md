# Decision: Memory Management for SURU Collections (0.4.0)

Date: 2026-12-12
Status: Accepted (user-approved)
Related: `docs/language/spec-0.4.md`, `docs/compiler/runtime.md`

## 1. Selected memory model

**Reference counting with copy-on-write (COW) value semantics.**

- Every collection object (list or map) has a reference count.
- Variables, parameters, and owned temporaries hold references.
- Reading a collection from a variable retains it; storing consumes the
  source reference and releases the slot's previous reference.
- Mutation first calls `suru_prepare_mutation(&slot)`: if the object is
  shared (refs > 1) it clones the storage and updates the slot; otherwise it
  reuses the storage. Mutation therefore never becomes visible through an
  alias (`vary ys as xs`, then mutate `xs` leaves `ys` unchanged).
- Scope exits, loop-iteration ends, and function returns release references
  exactly once.

## 2. Why this model

- **Safety**: no use-after-free or double-free when the ownership contract is
  followed; every release is paired with a retain or an ownership transfer.
- **Predictability**: reclamation is deterministic and tied to lexical scope
  and control flow, with no stop-the-world pauses.
- **Simplicity**: nested collections are deferred in 0.4, so collections
  contain only Int/Text/Bool values. Reference cycles are impossible and a
  tracing collector is unnecessary.
- **Aliasing clarity**: COW gives value semantics, so mutation through one
  binding cannot silently change another. This matches SURU's explicit style.
- **Native compilation**: the runtime is a small C library; no runtime root
  discovery or compiler-generated stack maps are required.
- **Self-hosting suitability**: the model is expressible in SURU itself later
  (an RC runtime and COW helpers are ordinary code).

## 3. Alternatives considered

| Model | Verdict |
|-------|---------|
| Automatic tracing GC | Rejected for 0.4: needs root tracking, stack maps or conservative scanning, and non-deterministic reclamation. Not required while cycles are impossible. |
| Unique ownership / moves | Rejected: assignment would invalidate the source, contradicting existing sharing (`vary ys as xs`) and making function passing cumbersome. |
| Region / arena allocation | Rejected: returning collections or keeping long-lived aliases requires escape analysis or promotion; lifetime is tied to regions, not values. |
| Hybrid RC + trial deletion GC | Deferred: unnecessary until nested collections or cycles exist. |
| Process-lifetime allocation | Rejected as permanent strategy (0.3 limitation): no reclamation, unacceptable for long-running programs and the self-hosting goal. |

## 4. Allocation behavior

- All runtime heap memory is allocated through one checked allocator.
- Overflow of `count * element_size` is a defined runtime error.
- Failure to allocate is a defined runtime error: diagnostic on stderr and
  nonzero exit. No null pointer is silently dereferenced.
- Lists grow geometrically on append; maps rehash when their load factor
  exceeds 0.75.
- Text literal storage remains LLVM global constants: immutable, static,
  and not counted by the runtime allocator.

## 5. Reclamation behavior

- When the last reference is released, the object frees its element/entry
  arrays, bucket array, and header.
- Reclamation happens at deterministic points: scope exit, loop iteration
  end, argument release after a call, and temporary release after use.
- A live-allocation counter (incremented per runtime allocation, decremented
  per free) supports leak tests and `suru_runtime_shutdown`.

## 6. Object lifetime and aliasing

- A collection lives as long as any binding, parameter, owned temporary, or
  iteration snapshot references it.
- Assignment aliases storage; mutation detaches via COW.
- `repeat each` retains a snapshot on entry and releases it at scope exit.
  Mutating the iterated variable inside the loop detaches the live binding;
  the loop still visits the snapshot.
- Only `vary` bindings may be mutation targets. `hold` bindings, parameters,
  and temporaries are rejected by semantic analysis.

## 7. Error handling

- Invalid index, missing key for `get`, duplicate key for `insert`, and
  absent key for `replace`/`remove` are defined runtime errors with source
  file/line where available and nonzero exit.
- Runtime errors terminate the process; no unwinding is required.
- Allocation failure follows the same defined-error path.
- Programmers avoid missing-key errors with `invoke contains using m, k`.

## 8. Performance implications

- Retain/release adds constant overhead per collection operation; text
  comparisons for map keys are content-based.
- COW may clone once per mutation while aliases or snapshots exist; mutation
  is in-place when unique.
- Map lookup uses FNV-1a hashing with linear probing; correctness precedes
  benchmark tuning.
- No optimization may reorder or eliminate collection operations that have
  observable effects (allocation, mutation, errors).

## 9. Future migration

- Nested collections will introduce cycles; then consider: trial-deletion,
  a tracing fallback collector, or a cycle-breaking rule. The object header
  and allocator are designed to add collector metadata later.
- Atomic reference counts can be added for concurrency; 0.4 remains
  single-threaded.
- Text ownership can move from static literals to refcounted/runtime strings
  without changing collection key equality (already content-based).
- Sets can reuse the map key/equality/hash machinery.
- The runtime API is written so a future SURU implementation can reproduce it.
