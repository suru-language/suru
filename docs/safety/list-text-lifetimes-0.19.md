# List of Text Lifetimes - Version 0.19

Status: implemented slice. Lifetime rules enforced by the C and SURU bounded
verifiers plus runtime checks.

## List lifetime

- A bounded List of Text lives in one function frame. `list.make` allocates
  entry-block storage charged `16 + cap*40` bytes against the shared
  `--bounded-stack-limit`; exceeding the limit is `stack-limit-exceeded`.
- The list cannot escape its function: List return (`storage-escape`), List
  parameter (`bounded-unsupported`), global List (`bounded-unsupported`),
  nested/collection embedding (`bounded-unsupported`), and user alias/copy
  (`storage-escape`) are rejected.
- Iteration snapshots are the only allowed alias and are compiler-generated;
  the list's origin union is mutated through the list identity so mutation
  during iteration cannot hide an element origin.

## Element lifetime

- Element backing storage must remain valid for every access through the
  list. Static literals/immutable globals are program-lived; borrowed
  parameter bytes live for the call; local stack `join`/`text_of` bytes live
  in the function frame for the whole invocation and are allowed only for
  non-loop-reused construction instructions (loop blocks reject with
  `storage-escape`).
- Iteration-scoped views (Text loop variable from a list snapshot or Text
  iteration) cannot be stored in a list or outer Text binding
  (`storage-escape`); direct use, output, equality, and passing to functions
  remain allowed within the iteration.
- Extracted Text (`at`) inherits the list's conservative element-origin
  union. Returning it is accepted only when the union contains no local,
  iteration or unknown origin (existing `text-return-local` /
  `unknown-storage`); borrowed-return summaries then carry the static/param
  origins to callers.

## Conflicts / unknown

Loads of a possibly-uninitialized List of Text binding and incompatible
list states at joins reject `text-lifetime-conflict`; operations on unknown
list/element state reject `unknown-storage`. CFG non-convergence rejects
`text-lifetime-conflict`.

## Limits

No per-element precision (conservative union); no list copy/region/owned
returns; no formal proof.
