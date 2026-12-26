# Text Provenance Verifier - Version 0.17

Status: implemented slice (prototype). C verifier `compiler/src/ir/bounded.c`
and SURU verifier `compiler/selfhost/ownership/*.suru` extended for bounded
Text provenance, capacity, frame accounting and rejection parity.

## C verifier (`compiler/src/ir/bounded.c`)

- Text provenance kinds per temp and slot: `NONE`, `STATIC`, `STACK`, `VIEW`,
  `ITER`; propagated through `const.text`, `load`/`store`, `global.load`/
  `global.init`, `text.at`, `text.char_at_byte`, `text.join`, `text.of`, and
  checked by `show`, equality, `collection.len`, `text.byte_len`,
  `text.advance`, `collection.detach`/`release`.
- Literal UTF-8 validation (`bnd_utf8_count`) rejects malformed literals with
  `invalid-utf8-literal`.
- Capacity inference: `bnd_text_temp_bound`/`bnd_text_slot_bound` (literal
  bytes, view 4, join checked sum, Int 20, Bool 5, global literal, slot max)
  with a cycle guard so self-referential growth returns unknown
  (`text-capacity-unknown`); overflow `text-capacity-overflow`.
- Frame accounting via `bnd_frame_add` for Text constructions and views
  (40 bytes descriptor; `cap+40` for join/of), checked against the shared
  stack limit (`stack-limit-exceeded`).
- Slots: `bnd_is_bounded_slot_name` now uses the last `$` suffix and accepts
  any non-negative numeric index (previously required `>= 1000`), so
  `_suru_entry` Text loop slots (`$each_snapshot$0`, `ch$1`) are valid while
  plain parameter/global names remain rejected. Globals use `global.*` ops
  and are validated separately (`bounded-unsupported` for mutable Text or
  non-Int/Bool/Text globals; immutable Text only from `const.text`).
- Function boundaries: reference parameters rejected (`bounded-unsupported`),
  reference/Text returns rejected (`storage-escape`), calls with
  reference params/args rejected.
- Fail-closed OOM: verifier allocations return `verification-oom` /
  `ownership-verification-oom`; the harness injects allocation failures on a
  Text program at every point (0..12) and asserts non-zero, non-crash,
  `verification-oom`.

## SURU verifier (`compiler/selfhost/ownership/`)

- `storage.suru`: bounded Text kind maps (`bnd_tkind`, `bnd_skind`) and
  kind get/set helpers; `bnd_local_slot` relaxed to accept any non-negative
  `$` numeric index (matching C; globals still detected via
  `own_slot_is_global`).
- `lifetimes.suru`: `bnd_utf8_bytes` (UTF-8 byte count via `char_code`),
  `bnd_find_temp_def`, `bnd_text_global_bound`, `bnd_text_temp_bound`,
  `bnd_text_slot_bound` (with the same self-cycle guard), and
  `bnd_account_text` (frame accounting + `stack-limit-exceeded`).
- `escapes.suru`: second pass tracks Text kinds for `const.text`, `load`,
  `store`, `global.load`, `show`, `text.at`, `text.char_at_byte`,
  `text.join`, `text.of`, `text.byte_len`, `text.advance`, Text `binop`
  (`eq`/`ne` only), `collection.len` Text, and `collection.detach`/`release`
  Text; enforces the iteration-view escape rule, local-slot rules and
  join capacity/overflow checks.
- SURU structured diagnostics (`--diagnostics=structured`) and OOM mode
  (`SURU_VERIFIER_MODE=1`, `SURU_TEST_ALLOC_FAIL_AFTER`) preserve
  `verify_failure class=<cls>` / `verification-oom` behavior.

## Parity fixes found while validating bounded Text

1. **Capacity cycle**: C and SURU both reject `set t to join(t, ...)` with
   `text-capacity-unknown`.
2. **Entry loop slots**: slot-name classification relaxed in both verifiers
   so Text iteration in `_suru_entry` works.
3. **Snapshot load typing**: the SURU IR model records snapshot loads with
   the type in `dest_type` and empty `a_type`; the SURU verifier accepts a
   Text load when either field is `Text`.
4. **Entry global release**: Text `collection.release` in `_suru_entry` is
   allowed for global slots (mirroring C's entry-global exception), so
   `text_global.suru` works; invalid targets remain `bounded-unsupported`.
5. **Dominance with unreachable predecessors**: the generic SURU verifier
   treated unreachable predecessors as failing dominance, causing
   `undefined-temp` on `leave repeat`. Fixed to ignore unreachable
   predecessors when checking dominance (matching `compiler/src/ir/ir.c`).
   This also fixed non-bounded `leave repeat` loops.
6. **Optimizer-inlined Text literals (`-O1`)**: local constant propagation
   folds `const.text` into the A operand of `IR_BINOP` (`a_temp = -1` with
   `a_text` in C; `a` = `%t-1` with `imm` in the SURU IR). Both bounded
   verifiers now accept an inline Text literal as a static operand for Text
   equality (`is`/`differs from`), and the C backend's `a_operand` emits the
   bounded static literal descriptor instead of the legacy Text constructor
   in bounded mode. Previously `show (text{a} is text{b})` failed at `-O1`
   with `unknown-storage`; the harness now builds/executes all valid Text
   fixtures at `-O1` on both pipelines.
7. **Call rejection parity**: the SURU bounded call branch now looks up the
   callee signature (`ir_mod_ret`, `ir_mod_param_order`/`ir_mod_param_types`)
   and rejects reference parameters/returns (and reference-typed arguments)
   with `bounded-unsupported`, matching C. Previously the class depended on
   function order (`storage-escape` or `unknown-storage` when the caller was
   verified before the callee). Fixtures `text_call_param_order.suru` and
   `text_call_ret_order.suru` cover caller-before-callee order.
8. **Optimized `leave` loop ownership join**: both the C
   (`compiler/src/ir/ownership.c`) and SURU (`ownership/model.suru`,
   `ownership/control_flow.suru`) ownership verifiers now allow joining an
   owned path with an absent path when the target block releases/detaches the
   slot before any other use, merging to owned (same result as the
   unoptimized loop-region rule). Previously removing the unreachable
   back-edge block at `-O1` made such loop exits fail with
   `ownership-join-mismatch`.

## Evidence

`scripts/check-bounded-memory.sh` section 14 asserts class parity for
Text rejections and exact stack-limit boundaries C vs SURU over 11 valid
fixtures at `-O0` and `-O1`; `bounded_programs` CTest covers the full fixture
set. `tests/ownership` fixtures are SIR-level and cannot express bounded Text
(source-only), so Text parity lives in the source fixtures and harness rather
than those SIR fixtures.

## Limits

Single ordered pass (not general dataflow); bounded Text metadata is not in
SIR 1; unknown kinds fail closed. The C verifier validates literal UTF-8
directly whereas the SURU pipeline rejects non-UTF-8 source at the lexer.
