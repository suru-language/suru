# SURU Features - Version 0.18

Status: release 0.18.0.

| Area | Status | Evidence / limits |
|---|---|---|
| Bounded Text params | Implemented slice | borrowed read-only descriptor pointer; literals/global/stack/views/nested call args; fixtures `text_param_multi`, `text_param_iterate`, `text_param_view_arg`, `text_param_rebind`, `text_branch_scope`; C/SURU parity |
| Borrowed Text returns | Implemented slice | static literal, parameter, `at` view of parameter, nested call result; branch/multiple-origin summaries; fixtures `text_return`, `text_view_escape`, `text_return_view_of_param`, `text_return_view_nested`, `text_return_branch`, `text_return_global_lit`, `text_early_return` |
| Local stack return rejection | Implemented | `text_return_local_join`, `text_return_local_of`, `text_return_view_of_local`, `text_call_local_escape` -> `text-return-local` both verifiers |
| CFG provenance/lifetime | Implemented slice | reachability, origins union, iteration scope, maybe-uninitialized join tracking with load rejection; loop semantics incl. leave/skip/optimized exit; `text_cfg_branch_slot`, `text_loop_reassign`, `text_loop_view`, `text_iterate_control` at `-O0`/`-O1`; C/SURU parity |
| Function summaries | Implemented slice | per-module return-origin summaries `{static, parameter(i)}`; module-qualified calls (`text_module_call`); recursive fixed point (`text_recursive_param` converges; `text_recursive_unbounded` -> `text-recursive-summary-unknown`); unknown summaries `text-summary-unknown` (C unit/logic; source unreachable) |
| Internal Text function ABI | Done | borrowed `ptr` params; hidden trailing caller out-descriptor + `void` return; `suru_bounded_text_copy` internal bounded symbol; both backends; public 84-symbol ABI unchanged |
| Diagnostics | Implemented | `text-borrow-invalid`, `text-return-local`, `text-borrow-escape`, `text-lifetime-conflict`, `text-summary-unknown`, `text-recursive-summary-unknown` + preserved classes; fixture parity `text_borrow_list` (`text-borrow-escape`), `text_param_charcode` (`text-borrow-invalid`) |
| Backends | Done slice | C and SURU LLVM backends support params/returns/calls/views; native C-vs-SURU parity at `-O0`/`-O1`; `opt`/`llc`/native output equality; legacy LLVM unchanged |
| Allocation-free audit | Done supported paths | wrappers, `nm` legacy-symbol audits on Text call paths, bounded runtime archive no heap; `suru_bounded_text_copy` allocation-free |
| Compatibility | Preserved | SIR 1 unchanged (bounded SIR still rejected); public runtime ABI 0.5/84 symbols unchanged; legacy RC/COW execution unchanged; 0.17 bounded Int/Bool/global/Text fixtures preserved; historical tags/baseline scripts unchanged |
| Docs/release | Done | spec/features, safety/compiler/runtime 0.18 docs, ADR, inventory 0.18, README/CHANGELOG/AGENTS/roadmap, benchmark, final report; full CTest/baseline recorded in final report |

Documented limitations: `join` with borrowed/unknown-bound operands ->
`text-capacity-unknown` (no dynamic capacity growth); Text collections,
borrowed Text in collections (`text-borrow-escape`), `char_code`/`gather`/
`read` on borrowed Text (`text-borrow-invalid`), mutable Text globals,
`fail_with` in bounded mode, source regions and SIR 2 remain rejected/deferred.
No formal proof or complete memory-safety claim.
