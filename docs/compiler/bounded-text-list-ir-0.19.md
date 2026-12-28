# Bounded Text List IR - Version 0.19

Status: implemented slice. IR ops and SIR 1 are unchanged; List of Text uses
the existing list ops with Text element types (`List of Text`).

## IR shapes

- `list.make List of Text(args...)`: `dest_type` is List of Text, `a_type` is
  the element type Text (including empty `empty List of Text` with no args);
  the bounded C verifier marks the dest temp and charges
  `16 + max(8,n)*40` frame bytes. The C backend allocates
  `alloca i64 (2 + cap*5)` in the entry block, writes header length/capacity,
  and for each element computes the slot pointer `gep i64, 2+5*i`, calls
  `suru_bounded_text_validate_full(elem)` then `suru_bounded_text_copy(slot,
  elem)`; the dest temp is bound to the storage pointer.
- `list.at` (`a_type` List of Text, `b_type` Int, `dest_type` Text): the
  bounded static pass charges +40 frame bytes (caller descriptor slot). The C
  backend allocates a `btext` entry slot and calls strict
  `suru_bounded_list_text_at(list, idx, out)`, binding dest to `out`; the
  SURU backend uses `llvm_entry_arr "{ ptr, i64, i64, i64, i64 }" 1` and the
  same call.
- `collection.len` for List of Text: `suru_bounded_list_text_len`.
- `list.append`/`list.replace`/`list.remove` records carry `slot`, `args`
  (for the selfhost model `a`/`b` are absent for mutations; the verifier
  extracts operands with `vfy_split_args`), and `a_type` List of Text. The
  backends call `suru_bounded_list_text_append/replace/remove(list, ...)`.
- `binop is/differs_from` on List of Text: bounded verifiers accept only
  bounded List of Text operands and Bool dest; backends call
  `suru_bounded_list_text_equal(a,b)` (i64 0/1) and never use
  `suru_equal_ref` or release calls.
- `collection.detach`/`release` on List of Text: no-op in bounded mode for
  local bounded slots.
- `repeat each` over List of Text keeps using `list.make` snapshot stores into
  `$each_snapshot$…`, `collection.len`, `list.at`, and stores into the loop
  variable slot; the verifier recognizes the snapshot load operand of
  `list.at` to mark the element view iteration-scoped.

## Metadata

No new IR op, field, SIR record, or legacy change. Verification metadata is
internal to the bounded verifiers (C `bounded.c`, SURU `borrowing.suru`).

## Backends

C `backend.c` and SURU `collections.suru`/`misc.suru`/`runtime_abi.suru`
implement the same lowering. Strict binaries link only
`libsuru-bounded-runtime.a`; `opt -passes=verify`, `llc`, native run and
legacy output parity verified at `-O0`/`-O1`. Legacy (non-bounded) LLVM
output is unchanged.

## Limits

No List of Text function params/returns/globals/nesting; no list copy; no new
IR/source syntax; bounded mode still requires `.suru` source (SIR 1 lacks
bounded metadata).
