# Compiler Dependencies - Version 0.21

Status: release 0.21.0. Complement to `compiler-dependencies-0.20.md`; legacy
ABI 0.5 and SIR 1 are unchanged.

## C reference toolchain

- `compiler/src/ir/bounded.c`: explicit alternative provenance states
  (`BndVal`, cap 8), exact List-of-Text origin tables (cap 64), capacity and
  fresh-result checking for `IR_MAP_SORTED_KEYS`, canonical detail capture,
  and `ir_bounded_verify_diag`.
- `compiler/src/ir/ir.c`: bounded verification forwards canonical detail via
  `ir_last_verify_detail`; generic IR line defaults for statement/expression
  instructions (existing messages keep their format).
- `compiler/src/main.c`: opt-in `--diagnostics=structured` for `build`/`run`.
- `compiler/src/backend/backend.c`: bounded `map.sorted_keys` lowering to
  `suru_bounded_map_sorted_keys` with entry-block List storage; legacy output
  unchanged.
- `runtime/bounded/bounded_coll.{c,h}`: allocation-free try/strict sorted-keys
  helpers; no new public symbols/error codes; `bounded_runtime.h` unchanged.
- Public 84-symbol legacy ABI unchanged; LLVM 21 usage remains confined to
  the C backend. SIR 1 writer/reader unchanged (line remains omitted).

## SURU-written compiler components

- `compiler/selfhost/ownership/borrowing.suru` and `escapes.suru`: alternative
  state helpers (`bnd_b_state_of`/`alts_of`/`cmerge_vals`), exact List origin
  helpers (`bnd_b_lx_*`), `map.sorted_keys` capacity/result handling,
  `vfy_set_site` context and internal List-origin token encoding.
- `compiler/selfhost/ownership/lifetimes.suru`: capacity chain coverage for
  sorted/sorted_keys and stack limits.
- `compiler/selfhost/verify/verify_model.suru`, `verifier.suru`: canonical
  detail fields, site setting and per-function reset.
- `compiler/selfhost/ir/ir_model.suru`, `ir_lower.suru`: internal source line
  attached to instruction records without changing canonical rendering or SIR
  output.
- `compiler/selfhost/backend/llvm/{instructions,misc,runtime_abi}.suru`:
  bounded `map.sorted_keys` lowering; `compiler/selfhost/driver/main.suru`:
  structured detail formatting with `-` fallbacks and control sanitization
  (line/op/variable populated from record/site).
- Manifests unchanged (all existing manifests already include the ownership
  units).

## Trust boundaries

C compiler/verifier reference, runtime platform/boundary C code, LLVM 21,
host libc/linker and bootstrap remain trusted. Compiler-host allocations and
OS startup are outside the bounded allocation-free guarantee.
