# Unsafe Boundaries (0.14)

Status: 0.14.0. Ordinary safe SURU source has no raw pointers, pointer
arithmetic, manual allocation/free, or arbitrary memory access. The
following interfaces are privileged implementation boundaries where the C
implementation or platform contract is trusted to satisfy preconditions.

## 1. Boundaries

- **Public runtime C ABI** (`runtime/suru_runtime.h`, 84 symbols): callers
  must pass valid Object/Text/List/Set/Map pointers and matching element/key
  kinds. 0.14 adds null/kind checks and bounds validation on entry points, but
  a wrong-kind or freed pointer cannot always be safely diagnosed after the
  fact; validation is not a sandbox.
- **Runtime bridge** (`runtime/runtime_bridge.c`): validates Text/Set
  kinds and arguments before SURU dispatch; retains borrowed inputs for the
  callee lifetime and falls back to C reference on invalid/deferred inputs.
  It may inspect private layout (`runtime_internal.h`) as privileged C code;
  SURU runtime units do not.
- **C runtime core/platform** (`suru_runtime.c`, `runtime_platform.c`):
  allocation accounting, libc I/O, environment/argv, process termination,
  LLVM-compiled native code, host linker.
- **SURU runtime units** (`runtime/suru/*.suru`): functions only; allowed
  public C primitives are allowlisted by `build-suru-runtime.sh`; no migrated
  public wrapper calls, no fail_with/I/O/recursion; all refs use runtime ABI.
- **Diagnostic-only instrumentation**: `SURU_RUNTIME_DEBUG` keeps a
  live-object registry and checks dead retain/release. It is test evidence,
  not production safety and not enabled by default.

## 2. Cyclic object graphs

Compiled SURU source uses finite, non-recursive value types, so it cannot
construct cyclic runtime object graphs through normal operations. A direct C
API caller can construct a cyclic graph (for example via
`suru_list_ref_kind(SURU_KIND_LIST, 0, ...)` plus `suru_list_append_ref`).
Such graphs are **outside the supported safe value model**; structural
equality is recursive without a cycle detector and is not guaranteed to
terminate on them. 0.14 does not add cycle support or change equality
semantics. Future cycle support requires a separate design decision.

## 3. Outside safe-source guarantee

Direct C/native callers, hand-written SIR/IR that bypasses verification, and
malformed/cyclic object graphs are outside the safe SURU source guarantee.
Runtime/platform code is reviewed and tested, not claimed universally
memory-safe.

## 4. Validation/fallback highlights

- Text `at` bridge prevalidates kind/index/UTF-8-through-target/range and
  falls back with original file/line; C reference also checks null/kind now.
- Set sorted dispatches Int/Bool; Text/nested/null/non-set fallback C.
- All public Text/collection accessors used by generated code check kind
  where they dereference object layout; collection mutation preparation
  requires a collection kind.
- Allocation-size calculations in seq/map growth and gather check overflow;
  `checked_alloc` checks multiplication overflow.
