# Bounded Backend Contract (0.16)

Status: 0.16.0. Applies to C reference backend and SURU-written LLVM backend
in `--bounded` mode; legacy non-bounded LLVM output unchanged.

## Contract

- Only verified bounded IR may be emitted; optimization output re-verified.
- Supported values: scalar Int/Bool, local stack fixed-capacity List of
  Int/Bool (`i64[cap+2]` header len/cap + i64 data; Bool canonical 0/1 with
  zext/trunc), static Int/Bool globals (Int i64 global align8, Bool i1 global
  align1), bounded show Int/Bool, scalar functions/calls.
- Local list lowering: `list.make` stack initializes header/elements; len/at
  bounds-checked; append/replace/remove capacity/bounds-checked and preserve
  data on failure; Bool uses bounded_bool helpers/zext/trunc; detach/release
  no-op for bounded stack lists; no retain/release/legacy list/global-guard
  calls.
- Globals lowering: direct `@g_<name>` static storage; global.init direct
  store (entry deterministic order verified); global.load/store direct load/
  store; no `suru_global_uninitialized` guard/runtime; hold immutable stores
  rejected by verifier/semantic; scalar store type matched.
- Entry: `suru_bounded_runtime_init`/`shutdown`, no legacy runtime init/args;
  bounded show via `suru_bounded_show_int/bool` raw write path.
- Bounded executables link only `libsuru-bounded-runtime.a`; unsupported ops
  fail before emission; opt verify/llc/native behavior matches across C and
  SURU backends; allocation wrapper/nm audits required.
- Stack limit from CLI `--bounded-stack-limit=N`/default 1 MiB; invalid config
  rejected; frame limit checked in verifier same both backends.
