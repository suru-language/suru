# Collection Lifetime Verifier - Version 0.19

Status: implemented slice. C reference `compiler/src/ir/bounded.c`; SURU
mirror `compiler/selfhost/ownership/borrowing.suru` (plus static rules in
`escapes.suru`, frame accounting in `lifetimes.suru`).

## Checks added

- Static pass: bounded List of Text type/marking (`bnd_is_text_list`),
  list.make element-type/Text checks, frame accounting, load/store
  marking/slot rules, List of Text length/at/mutations/cleanup/equality, and
  rejection of alias/copy stores except the `$each_snapshot$` slot.
- CFG pass: per-list element-origin union keyed by list identity (the
  `IR_LIST_MAKE` dest temp); list value states `@<id>` per temp/slot with
  present/maybe/unknown states; origins merged at joins; `at` propagates the
  union into a Text temp state (scope ITERATION when the operand is a
  snapshot-slot load); `append`/`replace` union element origins; `remove`
  keeps the union; equality/length check known list state; unknown element
  origins reject `unknown-storage`.
- Iteration-scoped values: storing an ITERATION-scope Text value into a List
  of Text or into an outer non-iteration Text slot rejects `storage-escape`;
  returning it rejects `text-return-local`.
- Local stack Text: origins `local` allowed for straight-line construction;
  Text state carries a `reused` flag set for `join`/`text_of` instructions in
  cyclic CFG blocks; inserting such a value into a list rejects
  `storage-escape`.
- Two-phase CFG run: fixpoint passes are compute-only/forgiving (missing
  states remain absent, no error), then (for final validation, not summary
  collection) a strict pass re-executes every reachable block with error
  reporting. This avoids spurious failures on provisional loop-carried list
  origins while still rejecting unknown states.
- Function summaries: 0.18 module-level Text return-origin summaries remain;
  `at` on a List of Text produces a Text temp whose origin union feeds the
  existing return summarization (parameter/static origins accepted; local
  rejected). No List of Text summaries (lists cannot cross functions).

## OOM

C `bounded.c` keeps the allocation-failure shim; new list state allocations
are checked and yield `verification-oom`. SURU verifier OOM mode covers the
new maps; harness injects failure at point 0 on `text_list_literal` and
asserts fail-closed.

## Evidence

`scripts/check-bounded-memory.sh` section 16: 11 valid List of Text fixtures
(+ 2 converted 0.18 fixtures) C/SURU output parity at `-O0`/`-O1` and legacy
differential; 9 rejection-class parity checks; 2 runtime-failure message
checks; exact frame boundaries; verifier OOM. Unit tests in
`tests/bounded/test_bounded_runtime.c` cover runtime storage/mutation/equality
in 180 checks.
