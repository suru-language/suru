# Bounded Global Storage (0.16)

Status: 0.16.0 first bounded static scalar slice implemented; Text/collection/
region source globals deferred.

## Representation/runtime interaction

- Int global: LLVM `@g_<name>` global i64 align 8 (8 static bytes).
- Bool global: LLVM `@g_<name>` global i1 align 1 (1 static byte; backend
  zext/trunc at boundaries).
- No heap allocation/legacy runtime `suru_global_uninitialized` guards or
  `global.init/load/store` runtime calls; bounded entry initializes directly
  in deterministic declaration order; bounded load/store direct.
- Compiler/verifier rules (see static-storage-0.16): scalar type only,
  deterministic entry init before calls/read, immutable hold/vary mutable
  store rules, order/duplicate/non-entry init rejection, reference globals
  rejected.
- Runtime shutdown needs no scalar global dynamic cleanup; static storage
  remains program-lifetime valid; no hidden initialization allocation.

## Backends/tests

C backend and SURU written LLVM backend both emit direct bounded globals;
`tests/bounded/programs/globals_scalars.suru` (hold g Int, vary b Bool,
vary n Int, function mutation/read) produces identical output through both
backends with allocation wrappers active and nm audit confirming no legacy
runtime/global-guard symbols. `global_order_bad.suru` rejected
`storage-order-violation`; `global_ref_unsupported.suru` rejected
`bounded-unsupported`; C/SURU class parity via structured diagnostics test.
No bounded Text/collection global support; legacy default path unchanged.
