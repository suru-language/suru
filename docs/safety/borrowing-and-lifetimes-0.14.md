# Borrowing and Lifetimes (0.14)

Status: 0.14.0. Borrowing is formalized first as a **compiler-internal**
analysis model; no source-level `borrow`/`move`/`ref`/`mut ref` syntax is
introduced.

## 1. Rules

- A borrowed reference cannot outlive the object it refers to.
- It cannot authorize destruction: releasing a borrowed value/location is
  `release-of-borrowed`.
- It cannot be treated as an owned value for transfer: returning or consuming
  a borrowed value where owned ownership is required is rejected, and
  mutation through a borrowed target is `mutation-of-borrowed`.
- Shared read access is valid for owned/shared/borrowed locations; loads from
  owned/shared locations produce owned temps in the existing ABI.
- Exclusive in-place mutation requires a unique owned target in the analysis.
  Shared collection storage must be detached first (`collection.detach`);
  the runtime's `suru_prepare_mutation` independently performs COW cloning
  when `refs != 1`.
- Ownership transfer does not leave two owners believing they hold exclusive
  responsibility: store/return transfer transitions the source temp to
  `transferred`; later use is `use-after-transfer`.

## 2. Current ABI reality

Generated SURU functions use owned-in (callee releases) / owned-out
references; the backend retains reference call arguments and releases caller
temporaries. No deployed runtime operation returns a borrowed reference.
Borrowed parameter/return checking is therefore tested through the
compiler-internal contract overlay (`tests/ownership/contracts.txt`); a
future borrowed-return ABI would require a separate backend/ABI design and is
out of scope for 0.14.

## 3. Lifetime evidence

- `tests/ownership/invalid/release_of_borrowed.sir` (borrowed param release)
- `tests/ownership/invalid/missing_transfer.sir` (borrowed param returned as
  owned)
- `tests/ownership/invalid/incorrect_contract.sir` (borrowed-return contract
  with owned return)
- valid owned-transfer/COW fixtures and the 54-program corpus accepted by
  C and SURU verifiers; runtime leak/sanitizer tests cover destruction.

## 4. Not yet guaranteed

Borrow tracking does not yet prove full borrow lifetimes through arbitrary
aliases/containers or infer borrows automatically; those are future work.
