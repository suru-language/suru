# SURU Features - Version 0.13

Status: release 0.13.0.

## 0.13 feature matrix

| Area | Status | Evidence |
|---|---|---|
| Text code-point access migrated | Done | `suru_text_at` bridge -> `suru_rt_text_at` (`runtime/suru/text.suru`); bridge prevalidates exact C success domain; errors fall back to `suru_ref_text_at` with original file/line |
| Sorted set views migrated (Int/Bool) | Done | `suru_set_sorted` bridge -> `suru_rt_set_sorted_{int,bool}` (`runtime/suru/set_algebra.suru`); insertion sort for Int, false-then-true selection for Bool; source unchanged |
| Sorted views fallback | Done | Text sets, nested/unsupported/mixed kinds, null/non-set, and empty/singleton non-orderable sets use C `suru_ref_set_sorted` preserving byte order and error strings |
| Text gather | Deferred (documented) | Kept C `suru_text_gather`; existing SURU units call `gather` builtin which lowers to this public symbol, so migration would create bridge re-entry; exact shallow semantics documented |
| Map sorted keys | Deferred (documented) | Kept C; typed SURU Map iteration would need per-value-kind specializations or a new generic primitive; Text ordering constraint also applies |
| Structural equality | Kept C + documented | `suru_equal_int/bool/ref` unchanged exact semantics; exhaustive nested/alias/null/type-mismatch tests added |
| Ownership | Done | Bridge retains borrowed inputs on SURU path only; fallback retains nothing; leak checks clean; new paths tested through allocation failure and sanitizers |
| Public ABI unchanged | Done | `runtime/suru_runtime.h` interface 0.5, 84 symbols; C-only and mixed archives export identical 84 public symbols; 18 internal `suru_rt_*` symbols |
| Bridge validation | Done | All new migrated symbols have validation/fallback documented in `runtime-migration-0.13.md`; static UTF-8 prevalidator in bridge; no exported helper added |
| No private layout in SURU units | Done | Inventory/source gates: functions only, allowed primitives, no migrated public calls |
| Differential tests | Done | `test_runtime_values` expanded to 803 checks; `runtime_differential` 39 checks over 11 C-backend + 12 LLVM-backend program fixtures incl. Map sorted-keys Text/Int/Bool; exact error/exit/ownership/alias/repeat/cleanup and deterministic mixed-archive rebuild coverage |
| Randomized differential | Done | fixed-seed deterministic 40-iteration Int/Bool sorted sets and 40 text_at code-point checks in value test (C-only vs mixed) |
| Failure injection | Done | fork + `suru_test_alloc_fail_after(0)` for text_at and `(0/1)` for sorted Int/Bool; exact diagnostics compared; existing 0.12 failure cases retained |
| Sanitizers | Done | ASan+UBSan+LSan sanitized C layers linked with emitted SURU object run full value test; bootstrap direct link sanitizer/leak test includes new APIs |
| LLVM backend performance | Measured / documented | 0.13 benchmark + before/after report and scaling gate; no emitted-`.ll` format change (see `docs/compiler/llvm-backend-performance-0.13.md`) |
| Inventory gate | Done | `docs/runtime/runtime-inventory-0.13.md` regenerated with 84 rows, internal symbols, migrated/deferred marking; `check-runtime-inventory.sh` updated to 0.13 expected migrated set |
| Docs / release | Done | 0.13 ADR, runtime docs, spec/features, README/CHANGELOG/roadmap/AGENTS, `scripts/test-v0130-baseline.sh` (run green from tag), final 0.13 report; annotated `v0.13.0` tag created |

## Release discipline

- No existing test or gate was removed or weakened.
- Deferred items are kept in C with explicit reasons and exact behavior
  documentation; no full-self-hosting or C-free claim is made.
- Version `0.13.0`; annotated tag `v0.13.0` created and
  `scripts/test-v0130-baseline.sh` green from the tag.
