# SURU Features - Version 0.21

Status: release 0.21.0.

| Area | Status | Evidence / limits |
|---|---|---|
| `map.sorted_keys` | Implemented slice | Fresh bounded `List of Int` with source-Map capacity; Int-key, Int/Bool-valued bounded maps; source preserved; `map_sorted_keys` fixture, rejection fixtures, C/SURU parity |
| Collection provenance | Implemented slice | Explicit absent/present/maybe/unknown, up to 8 path-exclusive alternatives, all-alternative consumers, overflow degrades to unknown; branch/loop joins accepted, alias/conflict rejected |
| List of Text exact origins | Implemented slice | Per-index origins up to 64 elements; constant replace/remove/append update exact table and whole-list union; joins index-by-index when static length matches, otherwise conservative union; constant `at` stays whole-list |
| Structured diagnostics | Implemented slice | Canonical single-line `verify_failure class=... function=... line=... op=... variable=...` with `-` unavailable; C opt-in `--diagnostics=structured`; SURU driver structured mode; C/SURU detail parity; default output unchanged |
| Runtime | Implemented slice | `suru_bounded_map_try_sorted_keys` / `suru_bounded_map_sorted_keys`; allocation-free; existing classes/error codes; no public ABI change |
| Verifier (C + SURU) | Implemented slice | map.sorted_keys capacity/fresh-result checks, provenance alternatives, exact List origins, canonical detail capture; parity on fixtures at `-O0`/`-O1` |
| Backends | Implemented slice | C `backend.c` + SURU `backend/llvm/{misc,runtime_abi,instructions}.suru` lower `map.sorted_keys` to bounded sorted-keys runtime call with entry-block List storage |
| Allocation-free audit | Done supported paths | wrappers active; bounded archive no heap symbols; strict binaries no legacy collection symbols; sorted-keys runtime tests under sanitizers; verifier OOM fail-closed C/SURU |
| Compatibility | Preserved | SIR 1 unchanged; public ABI 0.5/84 symbols unchanged; legacy RC/COW execution and legacy LLVM output unchanged; 0.15-0.20 bounded behavior preserved; self-hosted IR/SIR canonical rendering unchanged |
| Docs/release | Done | spec/features, safety/compiler/runtime 0.21 docs, ADR, inventory 0.21, README/CHANGELOG/AGENTS/roadmap, benchmark, final report |

Documented limits/deferred: bounded map.sorted_keys only for bounded scalar
Map; exact List-of-Text origins cap 64 and dynamic index/length fallback to
whole-list union; constant `at` not pruned (existing escape checks preserved);
collection alternatives cap 8; Map/Set params/returns/globals/nesting/Text and
mutation during iteration remain rejected; no heap/GC; no formal proof.
