# Collection Provenance CFG - Version 0.21

Status: implemented slice. Extends the 0.20 single-identity Map/Set and
0.19 List-of-Text CFG analysis with explicit alternatives and exact element
origins.

## State

- Map/Set and List-of-Text value states carry explicit absent/present/maybe/
  unknown state plus up to 8 creation-identity alternatives (`BndVal` with
  `BND_ALT_MAX=8` in C; `P@id@id`/`M@id@id`/`U` tokens in SURU).
- List-of-Text identities carry an exact per-index origin table while static
  length <= 64 (`BND_LIST_ORIGIN_EXACT_MAX=64`: `lxok`/`llen`/`lexact` in C;
  `E<len>`/`X<idx>_<origin>` tokens in SURU) and always retain the
  whole-list conservative origin union.
- Frozen snapshot flags are tracked per identity and OR-merged at joins.

## Joins and transfers

- Joins union present alternatives; absent/present becomes maybe retaining
  alternatives; unknown wins; more than 8 alternatives degrades to unknown.
  Different path-exclusive identities are accepted where every subsequent
  operation satisfies all alternatives; alias/conflict rejects with existing
  classes.
- All-alternative consumers: load/store/mutation/read/equality/freeze/release
  iterate alternatives; any unknown/maybe state rejects reads with
  `unknown-storage` (Map/Set) or `text-lifetime-conflict` (List of Text).
- Exact List origin joins merge index-by-index only when both sides have the
  same exact static length; otherwise exact state is dropped and the
  whole-list union is retained. Constant replace/remove/append update exact
  tables and recompute the union; dynamic indices/lengths fall back to union.
- Constant `list.at` remains whole-list based to preserve existing escape
  checks; exact pruning occurs through replace/remove/append origin updates.

## Fixpoint

Two-phase compute-only fixpoint followed by strict validation remains; state
change detection includes alternative sets and exact tables, and allocation
failure fails closed (`verification-oom`).
