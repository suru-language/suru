# SURU Memory Safety Specification (0.14)

Status: 0.14.0 foundation. This specification distinguishes four levels of
claim: **language rule**, **statically enforced**, **dynamically checked**,
and **platform/implementation contract**, and lists what is **not yet
guaranteed**.

## 1. Scope and definitions

Terms (see also `spec-0.14.md`): allocation, runtime object, owner, owned
reference, borrowed reference, shared value, lifetime, mutation, safe SURU
program, unsafe implementation boundary.

A **safe SURU program** is source accepted by the SURU front end, compiled
through the verified IR pipeline, and executed with the documented runtime
and platform contract. Ordinary safe SURU source has no raw pointers,
pointer arithmetic, arbitrary casts, or manual allocation/free operations.
`hold` makes a binding non-reassignable; it does not make the referenced
runtime object physically immutable or remove aliases. `vary` permits
reassignment; collection mutation is copy-on-write.

## 2. Memory-safety guarantees (supported operations)

The 0.14 model requires and checks:

- **Lifetime:** runtime objects may be accessed only while live; owned slots
  are released at scope/function/entry exit; borrowed values cannot be
  released or returned as owned.
- **Allocation:** checked allocation arithmetic and overflow guards; a single
  allocation/free path per object kind; Text bytes are inline in one block;
  allocation failure terminates via the defined `runtime_error` path rather
  than returning a partial value.
- **Access:** List/Set/Map/Text bounds checks and object-kind/element-kind
  checks before memory access; checked UTF-8 traversal for Text iteration,
  `at`, `length`, `byte_length`, `char_at_byte`, `advance`, `char_code`,
  `gather`, `read_text`.
- **Initialization:** only fully initialized objects are stored into runtime
  values; the ownership verifier rejects loads from uninitialized/released
  slots and temporaries that leak into function exit.
- **Type/representation:** tagged runtime values and kind/element-kind checks;
  collection mutation requires a detached unique target (verified statically
  and checked dynamically by COW detachment).
- **Failure cleanup:** runtime errors exit the process; constructs that fail
  after acquiring temporary buffers free them before reporting where the
  failure path returns to the caller; no partially initialized object escapes.
- **Unsafe boundaries:** C API callers and platform primitives must satisfy
  documented preconditions; passing malformed objects/kinds/cyclic graphs is
  outside the safe-source guarantee (see `unsafe-boundaries-0.14.md`).

## 3. Non-guarantees

Memory safety does not imply absence of logical bugs, algorithmic errors,
deadlocks, resource exhaustion, incorrect output, or non-memory security
vulnerabilities. Sanitizer/leak/failure-injection results are evidence, not
formal proof. C runtime/platform code is not universally proven memory-safe.

## 4. Enforcement layers

| Layer | 0.14 mechanism |
|---|---|
| Language semantics | finite non-recursive value types; no raw pointer/control syntax |
| Compiler static | C + SURU ownership verifiers over existing IR ops; run before and after optimization; backend requires verified IR |
| Compiler lowering | explicit retain/release/detach/scope-cleanup IR; optimizer releases dead folded reference temps |
| Runtime dynamic | kind/null/bounds/size checks, COW detachment, checked allocation, defined errors |
| Diagnostic builds | `SURU_RUNTIME_DEBUG` live-object registry detects dead retain/release; separated from production semantics |
| Platform contract | libc allocation/file/process primitives, LLVM/codegen, host linker; privileged boundary |

## 5. Not yet guaranteed / limitations

- Static ownership verification is a conservative dataflow foundation, not a
  machine-checked proof; alias/shared and loop-state approximations are
  documented in `ownership-model-0.14.md`.
- Borrowing is a compiler-internal contract overlay; source borrow/move
  syntax and full Rust-style lifetime checking are not implemented.
- Direct C API cyclic graphs are outside the supported model; structural
  equality has no cycle detector and this was not changed in 0.14.
- SURU verifier fixtures report canonical classes; detailed
  location/value/expected/actual diagnostics are complete on the C parity
  path, while the SURU self-hosted harness records the class text.
- C bootstrap compiler, C reference runtime/platform, LLVM 21, and host
  linker remain trusted dependencies.
- Debug lifecycle registry is bounded diagnostic instrumentation, not a
  production memory-safety guarantee.
