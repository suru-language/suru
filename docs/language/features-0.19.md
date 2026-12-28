# SURU Features - Version 0.19

Status: release 0.19.0.

| Area | Status | Evidence / limits |
|---|---|---|
| Bounded List of Text storage | Implemented slice | inline 40-byte descriptors after 16-byte header; `16 + cap*40` bytes; cap `max(8,count)`; frame accounting C/SURU exact boundaries `text_list_empty` 336/335, `text_list_literal`/`text_list_mutate` 496/495 |
| Construction / empty list | Implemented slice | `list{...}` validates element types/descriptors, copies via `suru_bounded_text_copy`; `empty List of Text`; fixtures `text_list_literal`, `text_list_empty`, `text_list_global_elem`, `text_list_local_elem` |
| length / at | Implemented slice | count of descriptors; checked `at` copies selected descriptor into caller slot (+40 frame), preserves origin union; `text_list_literal`, `text_list_param_elem`, runtime failure `text_list_index_bad` |
| append / replace / remove | Implemented slice | capacity checks, bounds checks, failure preserves list data, remove clears vacated slot; `text_list_mutate`, `text_list_capacity_exact`, runtime failure `text_list_capacity_bad`; unit tests `bounded_runtime` 180 checks |
| repeat each | Implemented slice | iteration descriptor copy carries element origins; skip/leave; `text_list_iterate`, `text_list_iter_cfg`… (`text_list_iter_call`) |
| Structural equality | Implemented slice | byte-length-aware element compare; `is`/`differs from`; `text_list_eq`; no temporary Text objects/heap; `suru_bounded_list_text_equal` and try API |
| Element provenance | Implemented slice | per-list conservative origin union via list identity (`IR_LIST_MAKE` dest temp); static/param/local origins; dynamic `at` uses union; `text_list_param_elem` returns extracted parameter view; `text_list_cfg` branch/loop merge |
| Lifetime/escape rules | Implemented slice | reject local return through `at` (`text_list_return_local`, `text_list_return_mix`), list return (`text_list_return_type`), list param/global/nested (`text_list_param`, `text_list_global`, `text_list_nested`), alias/copy (`text_list_alias`), iteration-view/loop-reused local insertion (`text_list_iter_escape`, `text_list_local_loop`); C/SURU class parity |
| CFG analysis | Done slice | forgiving compute-only fixpoint + strict validation pass; list identity origins merged at joins; snapshot-slot detection for iteration scope; `n_blocks*8+32` cap |
| Backends | Done slice | C and SURU LLVM lowering for all operations incl. equality; `opt`/`llc`/native parity at `-O0`/`-O1`; legacy output unchanged; no legacy retain/release/heap calls |
| Allocation-free audit | Done supported paths | wrappers active; bounded archive no heap symbols; strict binaries no legacy Text/List symbols; unit tests under ASan/UBSan/LSan |
| UTF-8 semantics | Preserved | descriptor-validated full UTF-8/scalar-length checks on insertion/at/equality; multibyte/4-byte elements; no byte/char index confusion |
| Compatibility | Preserved | SIR 1 unchanged (bounded SIR still rejected); public ABI 0.5/84 symbols unchanged; legacy RC/COW execution unchanged; 0.15-0.18 bounded behavior and tests preserved; converted `unsupported_text`/`text_borrow_list` fixtures |
| Docs/release | Done | spec/features, safety/compiler/runtime 0.19 docs, ADR, inventory 0.19, README/CHANGELOG/AGENTS/roadmap, benchmark, final report |

Documented decisions/limits: diagnostics reuse existing classes (no new
`text-list-*` classes added); list copy/alias rejected; per-list origins are
conservative (removal/replacement never drop origins); local Text constructed
inside a loop cannot be inserted into a list; `List of Text` cannot cross
function/global/collection boundaries; no heap/GC; no formal proof.
