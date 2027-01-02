# Bounded Collection Provenance - Version 0.21

Status: implemented slice. Explicit provenance states for bounded Map/Set and
List of Text identities in C (`compiler/src/ir/bounded.c`) and SURU
(`compiler/selfhost/ownership/{borrowing,escapes,lifetimes}.suru`).

## Explicit state model

Each bounded collection value (Map/Set identity or List of Text identity)
tracks a state and a set of creation-site identities:

- **absent**: no value on a path.
- **present**: value exists on every reachable path; one or more identity
  alternatives (creation temp of `map.make`, `set.make`, set algebra result,
  `sorted_keys`/`sorted` result or `list.make`).
- **maybe**: value exists on some paths only; alternatives are retained for
  recovery. Reads, stores and mutations reject with the existing class
  (`unknown-storage` for Map/Set, `text-lifetime-conflict` for List of Text
  where applicable).
- **unknown**: identity cannot be established (including more than 8
  alternatives); reads reject `unknown-storage`.

The fixed alternative cap is 8 (`BND_ALT_MAX` / `bnd_b_alt_max`). Joins union
alternatives for present+present paths; absent/present merges become maybe;
any unknown operand produces unknown; exceeding 8 alternatives degrades to
unknown. Order is deterministic and duplicate identities are eliminated.

## Consumer rules

- Reads (`get`, `contains`, `key_at`, `set.at`, `collection.len`, equality)
  require present state and validate every alternative in range.
- Stores require present source state; snapshot stores freeze every
  alternative; releases unfreeze every alternative and clear the slot state.
- Mutations require present slot state and no frozen alternative; otherwise
  `storage-escape` (mutation during iteration) or `unknown-storage`.
- Path-exclusive branch/loop-created identities join as alternatives and are
  accepted where all alternatives satisfy the operation; copy/alias of an
  existing identity remains rejected (`storage-escape`).
- Allocation failure in state construction/lookup fails closed
  (`verification-oom`).

## SURU encoding

Collection/list alternative states are encoded as `P@id@id` / `M@id@id` /
`U` tokens; `bnd_b_state_of`, `bnd_b_alts_of`, `bnd_b_cmerge_vals`,
`bnd_b_cvalid` and `bnd_b_calts` implement the same transitions as the C
`BndVal` helpers. Exact List of Text origin metadata is encoded in the list
origin state using additional tokens (`E<len>`, `X<idx>_<origin>`, `Z` for
fallback) ignored by origin-token consumers.
