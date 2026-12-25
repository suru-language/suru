# SURU Ownership Model (0.14)

Status: 0.14.0. Internal compiler model; these are not new source types or
syntax.

## 1. States

`uninitialized`, `owned`, `borrowed`, `shared`, `transferred`, `released`,
`invalid`, `unknown`; scalar locations (Int/Bool/Nothing) are untracked.
`absent` denotes an untracked location in the analysis map.

## 2. Locations and conventions

- **Slots**: parameters, locals (`name$1000+`), global slots (`g$N`), hidden
  loop snapshots. Reference parameters start owned (or borrowed when a
  compiler-internal contract overlay says so). Reference locals start
  untracked/dead until stored. Non-entry functions treat declared global
  reference slots as externally owned/live; entry initializes and releases
  globals.
- **Temporaries**: SSA reference temps produced by reference-returning ops
  start owned. Using a temp for a consuming operation releases/transfers it.
- **Load**: a reference load requires an initialized `owned`/`shared` slot
  (or a borrowed slot for a borrowed temp) and yields an owned temp; it does
  not itself change the source slot's ownership state.
- **Store**: consumes/transfers an owned source temp; releases the previous
  slot ownership. Storing a temp loaded from another slot marks both slots
  `shared`; storing a temp back into its own origin keeps the target owned.
- **Detach**: requires an owned/shared collection slot and produces a unique
  owned collection slot.
- **Release**: requires owned/shared (or rejects borrowed, released,
  uninitialized, transferred, invalid, unknown); transitions to `released`.
- **Mutation** (`list.append/replace/remove`, `map.insert/replace/remove`,
  `set.add/discard`): target must be owned and detached; a live temp loaded
  from the target also makes mutation invalid (`mutation-of-shared`), as do
  shared alias slots. Inserted/replaced reference temps are consumed.
- **Calls**: caller consumes argument temps (including in the callee copy);
  reference returns are owned temps (borrowed only under an explicit
  compiler-internal return contract). Discarding a reference return without
  binding/cleanup is `missing-cleanup`.
- **Returns**: reference return requires owned/shared temp (or borrowed under
  borrowed-return contract), transfers it to the caller, and every reachable
  exit must have released owned/shared slots/temps on that path. Entry exits
  must release globals before runtime shutdown.
- **`fail_with`**: diverging operation; process termination has no unwind
  cleanup obligation and paths after it do not contribute join states.
- **`global.init`/`global.store`**: consume/transfer a reference initializer
  or value; entry requires globals initialized before load/store and released
  once at exit; releasing a global outside entry is rejected.

## 3. Control-flow rules

- CFG in-states are joined at merge blocks. Owned+shared -> shared;
  absent/uninitialized/released are dead states; incompatible live/dead or
  state pairs are join errors; unknown/invalid are never accepted as proof.
- Loops use fixed-point iteration. SSA temps defined in a loop body do not
  flow around a back edge. A slot dead at loop-region entry (absent /
  uninitialized / released) may join live owned/shared on a back edge (null or
  first-write loop variables); a slot live before the loop cannot be released
  on one back edge while remaining owned on header entry—this is
  `loop-ownership-mismatch`.
- Unreachable blocks are ignored; all reachable return/exit paths are checked.

## 4. Function/collection contracts

Default convention for SURU functions: reference parameters are owned by the
callee (caller retains/transfers a copy and consumes its temp; callee releases
at exit); reference results are owned by the caller. Runtime/IR op categories
are classified in `classify.suru` / `ownership.c`; unsupported or unclassified
operations fail `unknown-ownership` rather than silently passing.

Compiler-internal side contracts (`tests/ownership/contracts.txt`,
`IrOwnershipContract` in C, `own_contracts` in SURU) can mark a parameter
borrowed or a reference return borrowed for fixtures/foundations. They are
not serialized in SIR 1 and do not change generated ABI or source syntax.

## 5. Error classes

`use-after-release`, `double-release`, `release-of-borrowed`,
`release-of-uninitialized`, `use-of-uninitialized`, `use-after-transfer`,
`missing-cleanup`, `invalid-global-state`, `invalid-global-release`,
`invalid-return-ownership`, `ownership-join-mismatch`,
`loop-ownership-mismatch`, `mutation-of-shared`, `mutation-of-borrowed`,
`unknown-ownership`. C messages include function/block/line, location,
expected/actual state; the SURU self-hosted path records the canonical class.

## 6. Known approximations

- Aliasing/shared tracking is conservative: it records slot sharing on
  store-of-load and live-temp-from-target mutations; it is not a full points-to
  analysis.
- Loop-state compatibility is a sound-direction approximation documented
  above; it accepts null-initialized loop variables overwritten in the body.
- Global cross-function initialization order is not flow-verified; entry
  init/release and runtime init guards cover the supported model.
- Borrowed-state checking is only over contract annotations/fixture overlays;
  normal generated code uses owned parameters/returns.
