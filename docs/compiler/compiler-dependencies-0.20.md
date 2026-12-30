# Compiler Dependencies - Version 0.20

Status: release 0.20.0. Complement to `compiler-dependencies-0.13.md` and
the 0.14-0.19 architecture docs; legacy ABI 0.5 and SIR 1 are unchanged.

## C reference toolchain

- Bootstrap/legacy C compiler: unchanged C11 sources; LLVM 21 usage remains
  confined to `compiler/src/backend/backend.c`; the C backend gains bounded
  Map/Set lowering only (static capacity inference + entry-block array
  allocation + bounded runtime calls).
- Bounded verifier: `compiler/src/ir/bounded.c` (self-contained, C11, no new
  files; the new `BndCVal` and frozen-snapshot arrays are internal).
- Bounded runtime: new `runtime/bounded/bounded_coll.{c,h}` compiled into
  `libsuru-bounded-runtime.a`; `bounded_runtime.h` adds error codes 19/20 and
  `runtime/platform/process_boundary.c` their messages. No heap/legacy runtime
  dependency.
- Public 84-symbol legacy ABI unchanged; internal runtime inventory in
  `docs/runtime/runtime-inventory-0.20.md`.

## SURU-written compiler components

- Verifier: `compiler/selfhost/ownership/borrowing.suru` extended with
  Map/Set identity (`bnd_b_*` coll helpers, `#C<id>` temp-map entries),
  frozen-snapshot tracking (`bnd_b_fmerge`), and read/equality provenance
  checks; `escapes.suru` static checks; `lifetimes.suru`
  `bnd_coll_slot_cap`/`bnd_coll_temp_cap`.
- Backend: `backend/llvm/collections.suru` (Map/Set make/lookups/mutations/
  algebra/sorted), `misc.suru` (equality), `runtime_abi.suru` declarations and
  arg specs, `functions.suru` helper wiring; entry arrays use the existing
  i64-array/entry alloca facilities.
- All five selfhost manifests already include `borrowing.suru`; no manifest
  change required in 0.20.

## Trust boundaries

C compiler/verifier reference, runtime platform/boundary C code, LLVM 21,
host libc/linker and bootstrap remain trusted; no new dependencies were
introduced. Compiler-host allocations and operating-system startup are
outside the bounded allocation-free guarantee.
