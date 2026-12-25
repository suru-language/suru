# Ownership IR Contract (0.14)

Status: 0.14.0. Authoritative compiler-internal ownership contract for
existing IR operations. SIR 1 format and runtime public ABI are unchanged.

## 1. Value classes and states

Reference kinds: Text, List, Set, Map. Scalars (Int, Bool, Nothing) have no
ownership state. Tracked states: uninitialized, owned, borrowed, shared,
transferred, released, invalid, unknown. A location absent from the state map
is untracked/dead unless it is a declared non-entry global (assumed live).

## 2. Function contract (default)

Reference parameters: **owned by callee** — call site retains/transfers a
copy; caller's argument temp ownership is consumed/released; callee releases
the parameter before exit. Reference returns: **owned by caller** — callee
transfers an owned/shared temp; caller receives owned. Side contracts can
mark a parameter or reference return borrowed for compiler-internal fixtures;
they are not serialized and do not change generated ABI.

## 3. Per-instruction contract

| IR op class | Reference operands | Result | Target/state rule |
|---|---|---|---|
| `const.text`, `text.of/join/at/gather/read/char_at_byte`, `args.arg`, list/set/map constructors/accessors returning refs, `set.*`, `map.key_at/sorted_keys`, user call returning ref | consumed temps where applicable | owned temp (borrowed if return contract) | statement call with ref result and no dest => `missing-cleanup` |
| `show`, `binop` equality/ref ops, `text.char_code/byte_len/advance`, `collection.len`, `file.exists`, `map.contains`, `set.contains`, `list.at/remove` scalar results, etc. | ref operand temps consumed/released | scalar | — |
| `load` (ref) | source slot borrowed/owned/shared; no source state change | owned temp (borrowed if source borrowed) | released/transferred/uninitialized => respective error |
| `store` | source temp transferred | — | previous slot released; store of load-origin temp into another slot marks origin+target shared |
| `collection.detach` | — | — | target valid collection owned/shared => owned; errors for dead/borrowed/etc |
| `collection.release` | — | — | target owned/shared => released; borrowed => release-of-borrowed; released => double-release; non-entry global => invalid-global-release |
| `list.append/replace/remove`, `map.insert/replace/remove`, `set.add/discard` | value/key ref temps consumed | — | target must be owned and not shared/live-loaded; otherwise mutation-of-shared/borrowed/etc |
| `global.init` | source temp transferred | — | entry initializes; non-entry global init allowed only for valid state; borrowed/transferred/invalid/unknown errors |
| `global.store` | source temp transferred | — | mutable global (existing check); initialized valid state; borrowed/invalid states error |
| `global.load` | — | owned temp (borrowed global edge) | entry requires initialized owned/shared; non-entry assumes declared global live |
| `ret` (ref) | return temp transferred (owned/shared) | — | borrowed requires borrowed-return contract else invalid-return-ownership; exit checks |
| `fail_with` | diverging | — | no unwind/cleanup obligation on this path |
| `unreachable` | — | — | exit cleanup checked |
| mutation/collection ops on Text/collection target slots | — | — | target type checked by existing verifier first |

Ref operand temps are consumed at each use; second use yields
use-after-release (or use-after-transfer after store/ret/global transfer);
borrowed temp use that requires ownership yields release-of-borrowed.

## 4. Exit and global rules

At every reachable `ret`/`unreachable`: reference owned/shared slots must be
released (non-entry declared globals excepted, externally owned); owned/shared
temps must be consumed; borrowed may drop; unknown/invalid are errors. Entry
exits must release all initialized globals before implicit runtime shutdown.
`global.init`/`store` consume initializer transfer. Non-entry functions treat
declared reference globals as live/owned externally.

## 5. Control-flow contract

Join lattice: same->same; owned+shared->shared; dead-group (absent/
uninitialized/released) compatible among themselves; loop-region special
case allows a slot dead at first entry to join live owned/shared (null/first-
write loop variables); incompatible states -> join/loop error. Loop regions
are loop headers plus forward reachable blocks; SSA temps defined in loops do
not flow around back edges. Unknown/invalid never accepted.

## 6. Compiler-side contract metadata

C: `typedef struct { const char *function; int param_index; int borrowed; }
IrOwnershipContract` passed only to `ir_ownership_verify_with_contracts`;
`param_index == -1` means reference return. SURU:
`own_contract_borrow(fn, index)` populates `own_contracts`, reset per fixture
harness. Normal lowering passes empty contracts.
