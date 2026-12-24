# Runtime ABI Compatibility (0.13)

Status: complete (0.13).

## 1. Public ABI unchanged

`runtime/suru_runtime.h` remains interface 0.5 and declares the same 84
`suru_*` functions and signatures as 0.12. No symbol was added, removed,
renamed, or given a changed contract.

Both archives export exactly the same 84 public `suru_*` symbols:

- `build/runtime/libsuru-runtime.a` (C-only reference);
- `build/runtime/libsuru-runtime-mixed.a` (C layers + SURU runtime object).

The ABI gate in `scripts/build-suru-runtime.sh` and RMS check in
`scripts/check-runtime-differential.sh` compare defined text symbols matching
`suru_*` after excluding internal `suru_rt_*` and `suru_ref_*` symbols.

## 2. Internal namespaces

| Prefix | Meaning | Visibility |
|---|---|---|
| public `suru_*` list (84) | Stable public ABI | Both archives |
| `suru_ref_*` | C reference bodies and fallback targets for migrated public symbols | Both archives; internal, excluded from public ABI |
| `suru_rt_*` | SURU-written implementations emitted by the SURU LLVM backend | Mixed archive only; internal bridge targets |

0.13 adds internal `suru_ref_text_at`, `suru_ref_set_sorted`,
`suru_rt_text_at`, `suru_rt_set_sorted_int`, and
`suru_rt_set_sorted_bool`. Adding internal symbols does not change interface
0.5. The mixed archive contains 18 `suru_rt_*` defined symbols (15 carried
from 0.12 plus 3 new) and 84 public symbols.

## 3. Compatibility rules

- ABI compatibility is checked from the C-only archive's public symbol set;
  the mixed archive must match it before promotion.
- Migration of an existing public symbol changes only its mixed-archive
  implementation path, not its name, signature, or ownership contract.
- C-only remains the bootstrap-safe reference and differential baseline;
  `scripts/build-selfhost.sh` and bootstrap harnesses pin it explicitly.
- Source compatibility is unchanged: no SURU language syntax or SIR 1 format
  changes are introduced in 0.13.

## 4. Archive selection

`compiler/src/main.c` selection order is unchanged: `SURU_RUNTIME_ARCHIVE`
override if set; else compiled-in mixed archive when readable; else
compiled-in C-only archive.
