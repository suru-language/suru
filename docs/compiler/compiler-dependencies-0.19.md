# Compiler Dependencies - Version 0.19

Status: release 0.19.0. Complement to `compiler-dependencies-0.13.md` and
the 0.14-0.18 architecture docs; legacy ABI 0.5 and SIR 1 are unchanged.

## C reference toolchain

- Bootstrap/legacy C compiler: unchanged C11 sources; LLVM 21 usage remains
  confined to `compiler/src/backend/backend.c`; C backend gains bounded
  List of Text lowering only.
- Bounded verifier: `compiler/src/ir/bounded.c` (self-contained, C11, no new
  files; the new `BND_O_*`/list state arrays are internal).
- Bounded runtime: new `runtime/bounded/bounded_list_text.{c,h}` compiled
  into `libsuru-bounded-runtime.a`; `suru_bounded_text_try_validate_full`
  added to `bounded_text.{c,h}`. No heap/legacy runtime dependency.
- Public 84-symbol legacy ABI unchanged; internal runtime inventory in
  `docs/runtime/runtime-inventory-0.19.md`.

## SURU-written compiler components

- Verifier: `compiler/selfhost/ownership/borrowing.suru` extended with list
  identity/origin state, snapshot/cycle maps and strict/fixpoint split;
  `escapes.suru` static checks; `lifetimes.suru` `bnd_account_text_list`.
- Backend: `backend/llvm/collections.suru` (List of Text make/at/len/append/
  replace/remove), `misc.suru` (equality), `runtime_abi.suru` declarations and
  arg specs, `types.suru` `llvm_is_text_list`; descriptor storage uses the
  existing i64-array/entry alloca facilities.
- All five selfhost manifests already include `borrowing.suru`; no manifest
  change required in 0.19.

## Trust boundaries

C compiler/verifier reference, runtime platform/boundary C code, LLVM 21,
host libc/linker and bootstrap remain trusted; no new dependencies were
introduced. Compiler-host allocations and operating-system startup are
outside the bounded allocation-free guarantee.
