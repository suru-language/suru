# Compiler Ownership Verifier (0.14)

Status: 0.14.0 implementation complete (foundation). Mirrored C and
SURU-written ownership analysis runs over existing IR operations; no SIR 1
or source-language format change.

## 1. Components

- **SURU**: `compiler/selfhost/ownership/model.suru` (states/join/map/contract
  helpers), `classify.suru` (instruction transition rules, cleanup),
  `control_flow.suru` (CFG origins, loop regions, fixed point, strict pass),
  `verify_function` hook in `compiler/selfhost/verify/verifier.suru`.
  Included in `units.verify`, `units.driver`, `units.optimizer`, `units.sir`,
  `units.ownership` manifests. Fixture driver:
  `compiler/selfhost/ownership/driver.suru` (`units.ownership.manifest`).
- **C parity**: `compiler/src/ir/ownership.c`, declared in
  `compiler/include/suru/ir.h`, invoked at the end of `ir_verify` after
  existing structural/type checks. `ir_ownership_verify_with_contracts`
  supports compiler-internal borrowed-parameter/return contract overlays.
- **Integration**: SURU `verify_function` calls `own_verify_function` after
  the existing instruction pass when no prior error; C `ir_verify` runs the
  ownership pass after existing checks. Existing structural/type/class
  first-error behavior is preserved. Optimizer output is re-verified in C
  `sir-build`/build pipeline and SURU driver (`verify_module` before/after
  `opt_run`), and backend paths require verified IR.

## 2. Analysis algorithm

- Per function: collect temp origins (`load`/`global.load`), loop headers
  (backward branch targets) and forward loop region; initialize entry state
  from reference params (owned, or borrowed via side contract) and, for
  non-entry functions, declared reference globals (externally owned/live).
- Propagate block in-states iteratively to fixed point. At joins merge states
  via lattice; loop regions skip SSA temp back-edge states and allow a slot
  dead at its first entry state to join live owned/shared (null/first-write
  loop variable); otherwise incompatibility is
  `ownership-join-mismatch`/`loop-ownership-mismatch`.
- Final strict pass in block order replays converged in-states and reports
  the first canonical error; diverging `fail_with` paths have no cleanup
  obligation; unreachable blocks are skipped.
- Runtime cost is linear per instruction plus small state-map operations;
  state maps are function-local and freed after each function.

## 3. Instruction transition table

See `docs/compiler/ownership-ir-contract-0.14.md` for the authoritative
consume/produce/target-requirement table. Summary: reference values produced
by constructors/accessors/loads are owned; store/call args/mutation values
consume; loads leave source slots unchanged; detach requires valid collection
and produces owned; release requires owned/shared; mutators require owned
target and no live temp loaded from target; returns transfer owned/shared;
exits clean up slots/temps; globals follow entry init/release vs non-entry
external ownership.

## 4. Diagnostics

Canonical classes: `use-after-release`, `double-release`,
`release-of-borrowed`, `release-of-uninitialized`, `use-of-uninitialized`,
`use-after-transfer`, `missing-cleanup`, `invalid-global-state`,
`invalid-global-release`, `invalid-return-ownership`,
`ownership-join-mismatch`, `loop-ownership-mismatch`,
`mutation-of-shared`, `mutation-of-borrowed`, `unknown-ownership`.
C diagnostics include function/block/line, location, expected/actual state;
CLI prefixes `ownership-<class>:`. Self-hosted harness records the class
text (detailed SURU diagnostic strings are future work; see limitations).

## 5. Fixtures and results

`tests/ownership/{valid,invalid}/*.sir` + `contracts.txt` +
`ownership_expected.txt`; C `test_ownership` and SURU ownership driver agree
on all 12 fixtures (`scripts/check-ownership-verify.sh`, CTest
`ownership_verify`). Existing 54-program SIR source corpus is accepted by
`selfhost_verify`. Invalid fixtures are rejected with the expected classes
(use-after-release, double-release, release-of-borrowed,
invalid-return-ownership for missing transfer/contract, missing-cleanup,
use-after-transfer, ownership-join-mismatch, loop-ownership-mismatch,
mutation-of-shared).

## 6. Limitations

Not a formal proof; alias/shared tracking is conservative; borrowed checking
uses side contracts rather than source-level borrow inference; globals cross-
function initialization order is not flow-verified; SURU diagnostic detail is
class-level.
