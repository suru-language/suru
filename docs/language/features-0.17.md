# SURU Features - Version 0.17

Status: release 0.17.0.

| Area | Status | Evidence / limits |
|---|---|---|
| Bounded Text descriptor | Implemented slice | 40-byte `{bytes, byte_len, scalar_len, capacity, kind}` (kinds static/stack/view), align 8; C `bounded_text.{c,h}`; C/SURU backends emit matching constants; unit tests `bounded_runtime` |
| Static Text literals | Implemented slice | exact UTF-8 bytes once + static descriptor; dedup verified in `text_literal.ll`; strict UTF-8 compile validation (`invalid-utf8-literal` C verifier; SURU lexer rejects non-UTF-8 source); empty/multibyte/multiline |
| Immutable literal Text globals | Implemented slice | `hold g as text{...}` direct static descriptor; mutable Text globals rejected `bounded-unsupported` |
| Scalar length / byte length | Implemented slice | scalar `length` O(1) from descriptor; internal `text.byte_len`; `text_length.suru` C/SURU parity |
| Scalar `at` views | Implemented slice | one-scalar non-owning view (`kind=3`); bounds/UTF-8 errors; `text_index.suru` and `text_index_bad.suru` |
| Text iteration | Implemented slice | `repeat each` scalar order via byte-len/char-at-byte/advance; `skip`/`leave`; `text_iterate*.suru`; no per-character heap |
| Bounded `show` | Implemented slice | exact bytes + newline, empty prints newline; bounded `suru_bounded_show_text`; no stdio heap |
| `join` / `text_of` | Implemented slice | stack buffer, compiler-inferred capacity (join sum, Int 20, Bool 5); `text_join*.suru`, `text_of.suru` incl. INT64_MIN/MAX; capacity failure preserves prior value |
| Equality / rebinding | Implemented slice | byte-length + raw-byte compare; local immutable/mutable rebinding among literals/joins; self-referential join growth rejected `text-capacity-unknown` |
| Capacity inference | Done | literal exact bytes, view 4, join checked sum, Int 20, Bool 5; checked frame add; `text-capacity-unknown`/`text-capacity-overflow`; exact stack-limit boundaries C/SURU (90/89, 234/233) |
| Text provenance/lifetime/escape | Implemented slice | C `bounded.c` + SURU `escapes/lifetimes/storage`; static/stack/view/iter kinds; local/global/return/param/collection rejections; derived-view/iteration escape rejected; SIR fixtures not applicable (bounded Text is source-only) |
| C/SURU verifier parity | Extended | Text rejection classes (`bounded-unsupported`, `storage-escape`, `text-capacity-unknown`), stack-limit boundaries, structured diagnostics, Text verifier OOM fail-closed; dominance fix for unreachable predecessors (`leave repeat`); inline Text literal operands accepted at `-O1`; call-order class parity and optimized leave-loop ownership joins |
| Backends | Done slice | C and SURU LLVM backends lower supported bounded Text; opt verify/llc/native C-vs-SURU output parity over 11 programs at `-O0` and `-O1`; legacy LLVM output unchanged |
| Allocation-free audit | Done supported paths | allocation wrappers active on all Text success/failure paths; bounded archive no heap symbols; strict Text binaries no legacy Text/runtime symbols; static literal dedup/emit determinism |
| Legacy differential | Done | legacy (non-bounded) output identical to bounded for all 11 overlapping Text programs (literals/length/at/iteration/control/show/join/of/equality/rebinding/global/chain) |
| Legacy compatibility | Preserved | default RC/COW runtime/ABI 84 symbols; SIR 1 legacy; bounded SIR rejected; existing 0.15/0.16 Int/Bool/global behavior and historical tags/baselines preserved |
| Docs/release | Done | spec/features, safety/compiler/runtime 0.17 docs, ADR, inventory 0.17, README/CHANGELOG/AGENTS/roadmap, benchmark, final report; clean build 0 warnings; full CTest result and baseline script recorded in final report |

Not claimed: Map/Set/nested/List of Text, Text parameters/returns, region
source values, full borrow inference, SIR 2, formal proof, complete memory
safety.
