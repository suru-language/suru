# Runtime Memory Model (0.14)

Status: 0.14.0. Runtime objects are reference-counted C `SuruObject` values
with tagged payloads. Text bytes are stored inline after the object header
(0.13) in one allocation; List/Set use a dynamic `V` sequence; Map uses
entries plus open-addressing buckets. Reference-typed children are retained
on insertion/construction and released on destruction.

## 1. Ownership and COW

- New objects start with `refs = 1`.
- `suru_retain`/`suru_release` manage live references; release of the last
  reference recursively releases reference children and frees owned arrays
  and the object block.
- `suru_prepare_mutation(slot)` validates a non-null collection kind, returns
  the object if `refs == 1`, otherwise clones (COW) and releases the old
  reference. List/Set/Map mutations operate on the detached target.
- Scalar payloads are inline; Bool values are normalized to 0/1 on
  construction; Text equality/hash cover raw bytes/codepoints as documented
  in 0.13.

## 2. 0.14 validation/guards

- Text length/byte-length/char-at-byte/advance/char-code/at/read/gather/join
  and show validate null/kind as applicable; gather validates element kind
  and part kinds; fail_with rejects non-Text messages; file_exists returns 0
  for non-Text.
- Map/sequence growth checks signed growth overflow; `checked_alloc` checks
  size multiplication overflow.
- `suru_prepare_mutation` rejects non-collection objects.
- Public ABI and ownership contracts are unchanged (84 symbols, interface
  0.5).

## 3. Failure and shutdown

Allocation failure calls `runtime_error` (diagnostic to stderr, process
exit); no partially initialized object is returned to safe code. Temporary
buffers acquired before a recoverable failure are freed on the error path
(`read_text`, `gather` etc.). Normal shutdown checks live allocations when
`SURU_RUNTIME_LEAK_CHECK` is set; generated entry code releases globals and
owned slots before `suru_runtime_shutdown`.

## 4. Debug lifecycle instrumentation

Compile with `-DSURU_RUNTIME_DEBUG` to register every live object and reject
retain/release of a pointer no longer in the live registry before
dereferencing it. This makes debug tests able to detect dead-object misuse
safely; it is bounded diagnostic instrumentation, not a production guarantee.
Production retain/release still has dead-refcount guards and refcount
overflow checks.

## 5. Unsafe C/native assumptions

The runtime trusts libc, the host linker, LLVM-generated code, and callers
who construct objects directly through the C ABI. Direct cyclic graphs are
unsupported (see `docs/safety/unsafe-boundaries-0.14.md`).
