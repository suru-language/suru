# SURU 0.9 Self-Hosted Optimizer

Status: implemented (M6). Applies to the SURU-written middle end
(`compiler/selfhost/optimizer/`). The C reference optimizer
(`compiler/src/optimizer/optimizer.c`) is unchanged and remains the authority
for the bootstrap pipeline.

## 1. Scope and parity contract

The self-hosted optimizer consumes the structured module snapshot produced by
lowering (`ir_mod_*`, see `selfhost-ir-contract-0.9.md`), runs the same passes
as the C optimizer, and renders the result with the shared instruction
renderer. The contract is **byte-identical optimized IR**:

```
suru ir <file> --optimized      ==      selfhost-optimizer --real -O1 <file>
```

for every program in `tests/selfhost/ir_corpus.txt`. `-O0` reproduces the
unoptimized `suru ir <file>` dump.

The passes are a deliberate port of the C implementation, including its
conservative quirks. They are not a re-design; diverging would break the
parity gate.

## 2. Units and order

`compiler/selfhost/units.optimizer.manifest` concatenates the front end, the
IR model and lowering, the verifier units, then:

```
optimizer_model, constant_folding, constant_propagation, dead_code,
branch_simplification, block_cleanup, optimizer, driver
```

| Unit | Responsibility |
|---|---|
| `optimizer_model.suru` | snapshot accessors (`opt_blocks_of`, `opt_put_block`, `opt_put_instr`), def/use lookup, argument parsing, constant construction, `effect_of` classification |
| `constant_folding.suru` | `fold_length` -> `fold_set_algebra` -> binop/unop, in that order |
| `constant_propagation.suru` | A-slot constant propagation |
| `dead_code.suru` | unused `const.*`/`load` removal |
| `branch_simplification.suru` | constant `br_cond` -> `br` |
| `block_cleanup.suru` | reference-based unreachable block removal |
| `optimizer.suru` | per-function fixpoint driver |
| `driver.suru` | corpus/`--real` modes, `-O0`/`-O1`, canonical dump order |

## 3. Pass semantics (exactly as the C reference)

### Constant folding
- Fold order per instruction: `fold_length`, then `fold_set_algebra`, then
  binop/unop. A fold in an earlier step short-circuits the later ones.
- `fold_length`: `collection.len` of a `list.make`/`set.make`/`map.make` whose
  elements (or key/value pairs) are all constants, or of a `const.text`
  operand, folds to `const.i64`. Text length counts **code points** (leading
  bytes), not bytes.
- `fold_set_algebra`: `set.union`/`set.intersection`/`set.difference` over two
  all-constant `set.make` operands folds to a single `set.make`, de-duplicated
  by constant value (Int value, Bool value, Text content). Union keeps A order
  then appends B-only elements; intersection/difference filter A.
- Arithmetic: `add`/`sub`/`mul` wrap (two's complement). `div`/`mod` are
  **never** folded when the divisor is zero or when the dividend is
  `Int64-min` and the divisor is `-1` (both trap at runtime).
- Comparisons `gt`/`lt`/`ge`/`le` on Int constants, `and`/`or` on Bool
  constants, and `eq`/`ne` on Bool or Int constants fold. Text `eq`/`ne`
  never folds.
- Unary `sub` of an Int constant folds with wrapping; `not` of a Bool
  constant folds.

### Constant propagation
- Only the **A** operand of `binop`/`unop`/`br_cond` is rewritten. When A's
  defining temp is a constant, A becomes `%t-1` and the constant text is
  retained in the hidden `imm` field (the C `a_temp = -1` marker plus
  `a_int`/`a_bool`/`a_text`).
- The propagation pass's changed flag is **ignored** by the driver, exactly
  like the C optimizer. Convergence is driven by the other passes.

### Dead code elimination
- Only `const.i64`, `const.bool`, `const.text`, and `load` instructions whose
  destination temp is unused anywhere in the function are removed.
  `binop`/`unop` results are never removed by this pass.

### Constant branch simplification
- A `br_cond` whose condition is a `const.bool` definition, or a propagated
  inline constant (`%t-1` + `imm`), becomes an unconditional `br` to the taken
  target.

### Unreachable block cleanup
- A block is kept when **any** terminator in the function references its
  label; `entry` is always kept. This is reference-based, not true CFG
  reachability, exactly like the C pass. Dropping a block rewrites the
  function's block order.

### Driver
- Per function, run fold, propagate, dce, const-branch, unreachable
  repeatedly until none of the changing passes reports a change.
- Level `< 1` runs no passes.

## 4. Effect classification

`effect_of(op)` is the SURU-space equivalent of the C
`instr_has_side_effects`:

| Class | Opcodes |
|---|---|
| `pure` | `const.i64`, `const.bool`, `const.text`, `binop`, `unop`, `load` |
| `effect` | everything else: `show`, `call`, `store`, collection construction/access/mutation, text ops, globals, `args.*`, `fail_with`, `file.exists`, `collection.detach/release`, terminators |

Only pure instructions are DCE candidates. Collection construction and access
are conservatively treated as effectful because construction allocates, access
may raise defined runtime errors, and the retain/release pair must execute
exactly once.

## 5. Snapshot and rendering notes

- Block instruction lists are map values; each pass reads the list, edits it,
  and writes it back with `opt_put_block` (maps are value types).
- Arguments are stored as the joined text produced by lowering, so the
  optimizer re-parses them (`opt_split_args`, `opt_split_pair`) rather than
  relying on structured arg lists.
- The renderer prints declared functions in declaration order and the
  synthetic `_suru_entry` function **last**, matching the C dump. The snapshot
  stores entry first because lowering creates it first.

## 6. Defects found and fixed during the port

- `choose_guarantees_return` (self-hosted semantic analyzer) skipped the first
  child of every arm, which is correct for `when` arms (child 0 is the
  condition) but wrong for `otherwise` arms (which have no condition child).
  Functions whose only guaranteed return was through `otherwise` were
  rejected with `missing_return`. Fixed by starting at child 0 for
  `otherwise`.
- Int literals were emitted from their raw token text, so `9223372036854775808`
  rendered unsigned instead of wrapping to `-9223372036854775808`. Lowering
  now normalizes through `text_to_int` (wrapping), matching the C lexer.

## 7. Testing

`scripts/check-selfhost-opt.sh` (CTest `selfhost_opt`) runs six checks:

1. the optimizer build has no diagnostics;
2. `-O1` output equals `suru ir --optimized` for every corpus program;
3. `-O1` output equals `tests/selfhost/optimizer_expected.txt`;
4. a second `-O1` run is byte-identical (determinism);
5. `-O0` runs cleanly;
6. `-O0` output equals the unoptimized `suru ir` dump.

`tests/selfhost/optimizer_expected.txt` pins the 54-program optimized dump
(1667 lines) so an accidental pass change is visible as a diff rather than a
silent behaviour change.
