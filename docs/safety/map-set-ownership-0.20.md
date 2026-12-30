# Map and Set Ownership - Version 0.20

Status: implemented slice. Ownership rules for bounded primitive Map/Set in
strict `--bounded` mode (C `compiler/src/ir/bounded.c` and SURU
`compiler/selfhost/ownership/{borrowing,escapes,lifetimes}.suru`).

## Identity model

Every bounded Map/Set value has exactly one storage identity: the temp
produced by `map.make`, `set.make`, or a Set-algebra result
(`set.union`/`set.intersection`/`set.difference`) — and the bounded list
result of `set.sorted`. A `store` binds a slot to the identity carried by its
source temp; a `load` restores the identity from the slot state. There is no
copy constructor: storing an identity temp into a slot is allowed only for a
fresh (`bnew`) make/algebra result or a compiler iteration snapshot
(`$each_snapshot$…`); any other store rejects `storage-escape` (user
copy/alias, reassignment from a loaded value).

Per CFG state the verifier tracks `{id, state}` for each temp and slot
(`BndCVal` in C; `@<id>` token in SURU), with states absent / present /
maybe. Reads (`get`, `contains`, `key_at`, `set.at`, `collection.len`,
equality) require present state in the strict pass; unknown state rejects
`unknown-storage`. Joins merge states: matching ids stay present, one-sided
presence becomes maybe with unknown id, and two different live ids fail
closed with `unknown-storage`.

## Lifetime rules

- Local to one function frame. Parameters reject `bounded-unsupported`;
  returns reject `storage-escape`; globals reject `bounded-unsupported`;
  nesting inside List/Map/Set or other collections rejects
  `bounded-unsupported`; Text keys/values/elements and non-Int keys or
  non-Int/Bool values/elements reject `bounded-unsupported`.
- `IR_COLLECTION_DETACH`/`IR_COLLECTION_RELEASE` on Map/Set are no-ops for
  local storage except that release clears the slot state and unfreezes an
  active snapshot identity.
- Iteration (`repeat each` over Map keys or Set elements) lowers through the
  compiler snapshot slot. Storing into the snapshot slot freezes the identity
  in both verifiers; mutating (`insert`/`replace`/`remove`/`add`/`discard`)
  a frozen identity rejects `storage-escape`
  (`mutation of a Map/Set during iteration is forbidden`). Releasing the
  snapshot clears the freeze, so mutation after the loop is allowed.

## Capacity accounting

Static capacity inference resolves identities to `max(8, count)` for make
operations, `capA+capB` / `min(capA,capB)` / `capA` for Set algebra, and
source capacity for `sorted`; it follows single-assignment load-through-store
chains. Unknown capacity rejects `unknown-storage`; overflow or capacity
above 1,048,576 rejects `invalid-capacity`. Frame charges are checked:
`16 + out_cap*16` for Map make, `16 + out_cap*8` for Set make/algebra/sorted.
