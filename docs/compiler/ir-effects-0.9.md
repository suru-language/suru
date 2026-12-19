# SURU 0.9 IR Effect Classification

Status: implemented (M6). Referenced by the self-hosted optimizer and verifier.

## 1. Why a classification exists

The optimizer may only remove or rewrite an instruction when doing so cannot
change observable behaviour. SURU IR has no explicit purity flag, so both the C
optimizer and the SURU optimizer classify opcodes by a fixed table. The table
must stay identical between the two implementations; the optimizer parity gate
(`scripts/check-selfhost-opt.sh`) fails if they drift.

## 2. The table

`effect_of(op)` returns `pure` for exactly these opcodes:

| Opcode | Why it is pure |
|---|---|
| `const.i64` | produces a value, no state |
| `const.bool` | produces a value, no state |
| `const.text` | produces a value; the literal is interned at lowering time, so re-executing or dropping it does not allocate user-visible storage |
| `binop` | arithmetic/comparison on already-evaluated operands; trapping cases are never folded |
| `unop` | as `binop` |
| `load` | reads a slot into a temp; no allocation, no refcount change |

Every other opcode returns `effect`:

| Group | Opcodes | Reason |
|---|---|---|
| output | `show` | writes stdout |
| calls | `call` | arbitrary callee behaviour |
| slots | `store` | mutates a slot |
| globals | `global.load`, `global.init`, `global.store` | module state; `global.load` may trap before initialisation |
| collection construction | `list.make`, `set.make`, `map.make` | allocates and retains elements |
| collection access | `list.at`, `set.at`, `map.get`, `map.contains`, `set.contains`, `map.key_at`, `collection.len` | may raise defined runtime errors |
| collection mutation | `list.append`, `list.replace`, `list.remove`, `map.insert`, `map.replace`, `map.remove`, `set.add`, `set.discard` | mutates storage; detach semantics |
| set algebra | `set.union`, `set.intersection`, `set.difference` | allocates a new set |
| sorted views | `set.sorted`, `map.sorted_keys` | allocates a list |
| text | `text.join`, `text.of`, `text.at`, `text.gather`, `text.read`, `text.byte_len`, `text.char_at_byte`, `text.advance` | allocates or reads files; `text.at` may trap |
| process | `args.count`, `args.arg`, `fail_with`, `file.exists` | reads process state; `fail_with` exits |
| ownership | `collection.detach`, `collection.release` | retain/release must execute exactly once |
| terminators | `br`, `br_cond`, `ret`, `unreachable` | control flow |

`load` is pure, but DCE still requires its destination to be unused; removing a
load never removes the store that produced the slot value.

## 3. How the classification is used

- **DCE** removes only pure opcodes that are additionally `const.*`/`load` and
  whose destination temp has no uses. `binop`/`unop` are pure but are not DCE
  candidates in this milestone, matching the C pass.
- **Constant folding** rewrites a pure instruction into a `const.*`; folding a
  trapping `div`/`mod` case is forbidden regardless of purity.
- **Constant propagation** only rewrites the A slot of `binop`/`unop`/`br_cond`,
  so it never has to consider effectful operand positions.
- **Unreachable block removal** is reference-based and independent of the
  effect table; blocks are kept if any terminator mentions them.

## 4. Invariants

1. `pure` instructions have no side effects and cannot trap for values that
   folding would produce. Trapping arithmetic is excluded by the fold guards,
   not by the table.
2. No pass removes or reorders `effect` instructions.
3. The table is closed over the current opcode set: adding an opcode requires
   adding it to exactly one side, in both the C and SURU implementations.
4. `effect_of` must agree with the C `instr_has_side_effects` complement. The
   parity gate compares optimized output over the whole corpus, so a mismatch
   in DCE-visible behaviour fails immediately.
