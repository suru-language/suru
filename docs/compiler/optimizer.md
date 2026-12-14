# SURU IR Optimizer

The optimizer operates on SURU IR (never on source text), after verification.
Passes preserve observable program behavior (stdout, stderr/defined runtime
errors, and exit status).

## 0.6 notes (set algebra, length, text access)

- `length` of a literal collection (`list{...}`, `set{...}`, `map{...}` with all
  constant elements) or a constant Text literal folds to an `Int` constant.
  The literal construction remains (it is side-effecting), so allocation
  behavior is unchanged.
- `union`/`intersection`/`difference` over literal sets with constant elements
  fold to an equivalent `set.make` of literal elements. Operand set
  constructions remain, so the number of runtime allocations is unchanged.
- New text/sorted/set-algebra operations are marked side-effecting and are never
  removed or reordered.
- Equivalence was re-run over all fixtures, including runtime-error programs.

## 0.5 notes (nested collections, sets, Text)

- All collection, set, Text, and ownership operations are side-effecting and
  are never reordered, duplicated, or removed.
- Text literals are runtime objects; text equality is never folded, and
  constant text is not propagated into comparisons.
- No loop optimization is added; `repeat each` is optimized only by the
  existing block-local passes.
- Equivalence tests compare stdout, stderr and exit status for every valid
  fixture, including defined runtime errors (bounds, missing keys). The
  same harness is used for `-O0` and `-O1`.
- Reference-count operations are never duplicated or removed by the
  optimizer: correctness of reclamation depends on their exact execution.

## Levels

- **`-O0` (default):** no optional passes. Lower → verify → backend.
- **`-O1`:** pipeline below, applied to fixpoint where noted.
- Invalid levels (`-O2`, `-O`, …) are a CLI usage error (exit 2).

## Passes (in order, 0.2)

1. **Constant folding** — `binop`/`unop` on constant operands become the
   constant result. Arithmetic follows the *normative* semantics in
   `spec-0.2.md` §8: wrap on add/sub/mul; **never fold** `div`/`mod` with a
   zero divisor or Int64-min ÷ −1 (runtime traps). Text `eq`/`ne` on two
   constants folds by string equality. Comparison folding on constants.
2. **Local constant propagation** — within a block, temps holding
   constants are substituted into later instructions; `store`→`load`
   forwarding per variable slot within a block (until the slot is stored
   again in the same block).
3. **Dead code elimination** — instructions whose destination temp has no
   uses are removed (iterate to fixpoint). Side-effecting instructions are
   never removed: `show`, `call`, `store`, terminators.
4. **Constant branch simplification** — `brc` on a constant becomes an
   unconditional `br` to the taken label (and the untaken label loses an
   edge).
5. **Unreachable block removal** — blocks (except `entry`) with no incoming
   edges are dropped.
6. **Redundant jump threading** — `br L` chains collapsed where correctness
   is local and obvious (a block containing only `br L` is bypassed).

Passes 1–5 repeat as a fixpoint pipeline until no change; then pass 6.

## Equivalence contract

For every valid program, `-O0` and `-O1` must produce **byte-identical**
stdout and equal exit status. Enforced by an automated harness over every
valid fixture (`tests/optimizer/` equivalence runner) on each `ctest`.

## Deferred

Loop optimizations, inlining, global propagation across calls, text-buffer
pooling, profile-guided passes — beyond 0.2.
