# SURU 0.9 Self-Hosted IR Verifier

Status: implemented (M5). Applies to the SURU-written middle end
(`compiler/selfhost/verify/`). The C reference verifier (`compiler/src/ir/ir.c`,
`ir_verify`) is unchanged and remains the authority for the bootstrap pipeline.

## 1. Scope

The verifier consumes the structured module snapshot produced by lowering
(`ir_mod_*`, see `selfhost-ir-contract-0.9.md`) and decides whether the IR is
well formed. It is a **decidable subset** of the C verifier:

- structural shape (entry block, one trailing terminator, unique labels, unique
  temp definitions);
- branch targets exist and the `br_cond` condition is `Bool`;
- every temp operand is defined, defined before use in the same block,
  dominated by its definition across blocks, and type-consistent;
- per-opcode operand/result type agreement;
- global slots exist, agree on type, and only mutable globals are stored;
- release operands are reference types and detach targets are collections;
- call signatures and `ret`/`give` results match the declared signature.

Full refcount/ownership **proof is out of scope**. The verifier checks the
statically decidable ownership shape only; leaks and double releases are covered
at runtime by `SURU_RUNTIME_LEAK_CHECK` and the sanitizer targets.

## 2. Units and order

`compiler/selfhost/units.verify.manifest` concatenates the front end, the IR
model and lowering, then the verifier units:

```
verify_model, verify_structure, verify_control_flow, verify_types,
verify_ownership, verifier, verify_fixtures, driver
```

`ir/driver.suru` is deliberately **excluded**: the canonical IR dump
(`suru ir` parity) must stay free of verification output.

| Unit | Responsibility |
|---|---|
| `verify_model.suru` | shared state, error classes, record helpers, arg splitting, slot-name parsing |
| `verify_structure.suru` | block indexing, terminators, unique labels, entry block, temp definitions |
| `verify_control_flow.suru` | predecessors, reachability, dominators, branch targets, `br_cond` type, generic temp-use |
| `verify_types.suru` | per-opcode operand/result type checks |
| `verify_ownership.suru` | global ops, release/detach ownership shape |
| `verifier.suru` | call signatures, returns, per-function/module orchestration |
| `verify_fixtures.suru` | in-memory malformed fixtures and `FIXTURE` reporting |
| `driver.suru` | corpus verification + fixture run (`VERIFY`/`FIXTURE` lines) |

## 3. State

Verifier state lives in module globals (`verify_model.suru`) so the check units
share it without passing nested structures:

| Global | Meaning |
|---|---|
| `vfy_class` | first recorded error class (empty = valid) |
| `vfy_fn`, `vfy_ret` | current function name and declared return type |
| `vfy_def_block`, `vfy_def_idx`, `vfy_def_type` | temp -> defining block, instruction index, type |
| `vfy_block_index`, `vfy_order`, `vfy_nblocks` | block -> index, block order, block count |
| `vfy_reach` | block -> reachable from `entry` |
| `vfy_pred` | block -> predecessor list |
| `vfy_doms` | `"use|def"` -> definition dominates use |

Dominators are a pair matrix keyed `"<use>|<def>"` rather than a nested map,
because nested generic map values are not supported by the current type system.

## 4. Canonical error classes (first error wins)

| Class | Condition |
|---|---|
| `missing-terminator` | a block does not end with exactly one terminator, or a terminator is not last |
| `duplicate-label` | two blocks share a label |
| `no-entry` | a function has no `entry` block |
| `duplicate-temp` | a temp is defined more than once |
| `undefined-temp` | a temp operand is undefined, used before its definition, used in an unreachable block, or not dominated by its definition |
| `bad-branch-target` | `br`/`br_cond` target a label that does not exist |
| `type-mismatch` | operand/result types disagree with the opcode rules, or the `br_cond` condition is not `Bool` |
| `undefined-global` | a global op names a slot absent from the global table, or the op type disagrees with the declaration |
| `immutable-global-store` | `global.store` targets a `hold` global |
| `bad-release` | `collection.release` operand is not a reference type, or `collection.detach` target is not a collection |
| `bad-signature` | call target missing, wrong arity, or argument type disagrees with the callee |
| `bad-return` | `ret` value disagrees with the declared return type, or a typed function returns no value / a `Nothing` function returns one |
| `unknown-op` | reserved for an opcode outside the known set |

`vfy_fail` records only the first class; later checks still run but do not
overwrite it, matching the C verifier's first-failure-wins behaviour.

## 5. Checks in detail

- **Structural pass** (`structural_pass`): per block, count terminators, require
  exactly one and require it last; require an `entry` block; verify unique
  labels; then `def_pass` records each temp definition.
- **Control flow**: `check_branch_targets` verifies every terminator target
  exists; `compute_preds` builds the predecessor relation from terminators;
  `compute_reach` marks blocks reachable from `entry`; `compute_dominators` runs
  the same iterative dominator computation as `ir.c` (initialise reachable sets,
  entry dominates only itself, then shrink sets by predecessor intersection).
- **Temp use** (`check_temp_use`): for each temp operand, same-block use must be
  ordered after its definition; cross-block use must be reachable and dominated;
  the operand type must match the expected type when both are known.
- **Types** (`check_instr_types`): opcode-specific rules mirroring `ir.c`. Every
  check is tolerant: when a type field is absent the check is skipped, matching
  the C `TYPE_NONE` behaviour.
- **Ownership** (`check_ownership`): global slot names (`name$idx` -> `name`)
  must be declared; the op type must match the declaration; only `vary` globals
  may be stored; `collection.release` requires a reference type and
  `collection.detach` requires a collection type.
- **Signatures/returns** (`check_call_signature`, `check_return`): callee exists,
  arity matches, each argument type matches the parameter type, the result type
  matches the declared return; `ret` matches the function's return type.

## 6. Snapshot quirks handled

The IR model renders arguments as text (`", "`-joined), with map entries joined
as `"%tK to %tV"`. The verifier therefore:

- treats a text as a temp only when it is `%t` followed by digits, so a joined
  pair like `"%t0 to %t1"` is never mistaken for a temp;
- splits argument lists on `", "` and re-checks each part;
- strips the `$<idx>` suffix from global slots before looking them up.

These are deliberate, documented adaptations of the structured snapshot; the
canonical IR text and the C verifier are unaffected.

## 7. Testing

`scripts/check-selfhost-verify.sh` (CTest `selfhost_verify`) builds the verifier
from the manifest and compares its output byte-for-byte with
`tests/selfhost/verify_expected.txt`:

- 54 `VERIFY <path> ok` lines — every program in `tests/selfhost/ir_corpus.txt`
  is accepted after lowering;
- 12 `FIXTURE <name> <expected> <actual>` lines — in-memory malformed modules,
  one per canonical class, each rejected with the expected class:

  `valid, undefined_temp, duplicate_temp, missing_terminator, bad_branch_target,
  type_mismatch, undefined_global, bad_release, bad_signature, bad_return,
  no_entry, immutable_global_store`

The harness also asserts the counts (54 accepted programs, 12 fixtures), so a
corpus edit that silently drops programs is a failure rather than a pass.

The malformed fixtures are built in memory (`verify_fixtures.suru`) using the
snapshot builders (`snapshot_fn`, `snapshot_param`, `snapshot_globals`) rather
than parsed from text. Malformed SIR text fixtures under
`tests/selfhost/sir_invalid/` and a differential class comparison against a C
SIR reader are deferred to the SIR phase (M7), where the shared input format
exists.

## 8. Evidence

- `scripts/check-selfhost-verify.sh`: 3 checks passed (54 programs, 12 fixtures).
- `ctest`: 31/31 (adds `selfhost_verify`).
- `scripts/check-selfhost-ir.sh`: unchanged, byte-identical IR parity over the
  54-entry corpus.
