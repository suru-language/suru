# SURU Features - Version 0.20

Status: release 0.20.0.

| Area | Status | Evidence / limits |
|---|---|---|
| Bounded Map storage | Implemented slice | 16-byte header + dense i64 key/value pairs (`16 + cap*16` bytes); cap `max(8,count)`/8; limit 1,048,576; `Map of Int to Int/Bool` only; frame `map_literal` 144 |
| Bounded Set storage | Implemented slice | 16-byte header + dense i64 elements (`16 + cap*8` bytes); cap `max(8,count)`/8; `Set of Int/Bool` only; frame `set_literal` 80 |
| Map operations | Implemented slice | `map{...}`, `empty Map of ...`, `length`, `contains`, `get`, `insert`, `replace`, `remove`, `key_at`, `repeat each`, equality; fixtures `map_literal`, `map_mutate`, `map_eq`, `map_bool`; runtime failures `map_dup_key`, `map_get_missing`, `map_replace_missing` |
| Set operations | Implemented slice | `set{...}`, `empty Set of ...`, `length`, `contains`, `add`, `discard`, `at`, `repeat each`, equality; fixtures `set_literal`, `set_mutate`, `set_bool`, `set_eq` |
| Set algebra | Implemented slice | `union` (`capA+capB`), `intersection` (`min(capA,capB)`), `difference` (`capA`); fixture `set_algebra`; result frame `464` for 3+2 sets (union cap 16, intersection/difference/sorted results) |
| Sorted sets | Implemented slice | `sorted` on bounded Set -> bounded `List of Int/Bool` with source-set capacity, ascending (false < true); fixture `set_sorted`; `map.sorted_keys` deferred (`bounded-unsupported`) |
| Runtime | Implemented slice | allocation-free `runtime/bounded/bounded_coll.{c,h}` try/strict APIs; new error codes 19 `duplicate map key` / 20 `map key missing`; no heap, no legacy calls; `bounded_runtime` 255 checks |
| Verifier (C + SURU) | Implemented slice | static capacity inference + single-identity state (`BndCVal` / `@<id>` tokens), store/load/snapshot tracking, mutation-during-iteration rejection, read/equality provenance, CFG merges; parity on 15 valid + 13 rejection + 3 runtime-failure fixtures at `-O0`/`-O1` |
| Backends | Implemented slice | C `backend.c` + SURU `backend/llvm/{collections,misc,runtime_abi,functions}.suru`; entry-block stack arrays, capacity pre-scan, bounded runtime calls; no legacy Map/Set symbols; `opt -passes=verify`/`llc`/native parity |
| Lifetime/escape rules | Implemented slice | local-only; params (`bounded-unsupported`), returns (`storage-escape`), globals/nesting/Text/non-primitive key or value (`bounded-unsupported`), copy/alias (`storage-escape`), mutation during iteration (`storage-escape`) |
| Allocation-free audit | Done supported paths | wrappers active; bounded archive no heap symbols; strict binaries no legacy collection symbols; section 17 stack boundaries `map_literal` 144/143, `set_literal` 80/79, `set_algebra` 464/463, `set_sorted` 320/319, `set_eq` 400/399; verifier OOM fail-closed C/SURU |
| Compatibility | Preserved | SIR 1 unchanged (bounded SIR still rejected); public ABI 0.5/84 symbols unchanged; legacy RC/COW execution and legacy LLVM output unchanged; 0.15-0.19 bounded behavior preserved |
| Docs/release | Done | spec/features, safety/compiler/runtime 0.20 docs, ADR, inventory 0.20, README/CHANGELOG/AGENTS/roadmap, benchmark, final report |

Documented decisions/limits: dense insertion-order storage (no hashing);
single local identity per Map/Set; diagnostics reuse existing classes with
two new runtime error codes; `map.sorted_keys` deferred; Map/Set of Text and
nested/param/return/global forms rejected; no heap/GC; no formal proof.
