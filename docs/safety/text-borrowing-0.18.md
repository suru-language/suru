# Text Borrowing - Version 0.18

Status: implemented slice. Bounded Text parameters are borrowed, read-only
values in strict mode; no source ownership/borrow syntax is introduced.

## Model

- A parameter descriptor is passed as a pointer to the 40-byte
  `SuruBoundedText`. The descriptor's backing bytes belong to the caller
  (static literal storage or caller-owned storage) for the entire call.
- The callee may: `length`, `at` (views), `repeat each`, `show`, `is`/
  `differs from`, pass the value to another verified Text function, copy the
  descriptor into local bindings, and derive views from it. Derived views
  retain the parameter's backing-storage origin set.
- The callee may not mutate backing bytes (no bounded operation does), may not
  release/retain the borrowed value (bounded call paths emit no
  retain/release), may not store it in a collection
  (`text-borrow-escape`/`bounded-unsupported`), and may not return it unless
  its origin is a valid borrowed-return origin.
- Descriptor copies are permitted: copying a descriptor does not copy or
  transfer backing bytes. A local binding may be rebound among supported
  values; origin unions are tracked by the CFG dataflow.

## Parameter representation

`ptr` descriptor by value (pointer passed in an LLVM `ptr` argument); ABI tag
`BND_DESC_CALLER` in the verifier. Alignment 8, 40 bytes. Both backends use
the same convention; the public legacy ABI is unchanged.

## Restrictions and diagnostics

- Non-Text reference parameters remain `bounded-unsupported`.
- Passing an argument with unknown provenance: `unknown-storage`.
- Borrowed value stored in a collection: `text-borrow-escape` (e.g.
  `text_borrow_list`); generic Text collections remain unsupported.
- Unsupported operations on a borrowed parameter (`char_code`, `gather`,
  `read`): `text-borrow-invalid` (`text_param_charcode`).
- Release/detach of the compiler-emitted Text parameter cleanup is a no-op;
  user-visible release of a borrowed value is not expressible.

## Limits

Borrowing is interprocedural only through verified in-module functions
(module-qualified calls included); external/unverified functions are rejected
(`text-summary-unknown`). There is no first-class function value, callback or
region-parameter borrowing in 0.18.
