# Map and Set Escape Analysis - Version 0.20

Status: implemented slice. Diagnostics and rejection matrix for bounded
primitive Map/Set in strict `--bounded` mode.

## Rejection matrix (C class = SURU class)

| Case | Fixture | Class |
|---|---|---|
| Map/Set function parameter | `map_param` | `bounded-unsupported` |
| Map/Set return from function | `map_return` | `storage-escape` |
| Global Map (`hold g as map{...}`) | `map_global` | `bounded-unsupported` |
| Text Map key/value, non-primitive forms | `map_text_key`, `map_text_value` | `bounded-unsupported` |
| Bool Map key (`Map of Bool to Int`) | `map_bool_key` | `bounded-unsupported` |
| Map inside List (`list{map{...}}`) | `map_nested` | `bounded-unsupported` |
| Set inside List (`list{set{...}}`) | `set_nested_list` | `bounded-unsupported` |
| User copy/alias (`vary n as m`, `vary t as s`) | `map_alias`, `set_alias` | `storage-escape` |
| Mutation during `repeat each` | `map_iter_mutate`, `set_iter_mutate` | `storage-escape` |
| `map.sorted_keys` | `map_sorted_keys` | `bounded-unsupported` |
| Invalid Set algebra capacity / overflow | (static pass) | `invalid-capacity` |
| Unknown capacity/provenance | (CFG pass) | `unknown-storage` |
| Frame limit exceeded | `--bounded-stack-limit` | `stack-limit-exceeded` |
| Verifier allocation failure | OOM injection | `verification-oom` |

Mutation after an iteration loop finishes is accepted (`set_iter_mutate_after`):
releasing the compiler snapshot clears the frozen identity.

## Runtime failure matrix (identical messages C and SURU)

| Case | Fixture | Message | Exit |
|---|---|---|---|
| Duplicate Map key on `insert`/literal | `map_dup_key` | `bounded runtime: duplicate map key` | 1 |
| Missing key on `get` | `map_get_missing` | `bounded runtime: map key missing` | 1 |
| Missing key on `replace`/`remove` | `map_replace_missing` | `bounded runtime: map key missing` | 1 |

Out-of-range `key_at`/`at`, capacity exhaustion, and non-canonical Bool use
the existing bounded runtime messages (`collection index out of range`,
`fixed-capacity collection exhausted`, `invalid collection element`).

## Mapping notes

Diagnostics reuse existing bounded classes; the only new surface is the two
runtime error codes 19/20 in `runtime/bounded/bounded_runtime.h` and the
message table in `runtime/platform/process_boundary.c`. No `map-*`/`set-*`
compile-time classes were added, per spec guidance to avoid redundant
categories. Verifier rejection occurs before code generation on both C and
SURU pipelines at `-O0` and `-O1`.
