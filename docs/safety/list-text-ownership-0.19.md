# List of Text Ownership - Version 0.19

Status: implemented slice. The list descriptor storage and Text backing
storage have separate ownership.

## Two kinds of storage

- **List descriptor storage**: owned by the local function frame; fixed
  capacity; released by the frame (bounded cleanup is a deterministic no-op).
  A list is created once by `list.make` and initialized into one local slot;
  assignment/copy to another slot (`hold ys as xs`, reassignment) is rejected
  (`storage-escape`), except the compiler-generated iteration snapshot alias
  (`$each_snapshot$…`).
- **Element backing storage**: the bytes referenced by each element
  descriptor. The list never copies, retains, releases, or frees these bytes;
  it only stores descriptor copies. Existing backing owners (static storage,
  caller frame for borrowed parameters, function frame for local stack Text)
  remain responsible for their lifetime.

## Mutations

- `append`/`replace` copy a validated descriptor into the inline slot and
  update the conservative element-origin union; they never transfer backing
  ownership.
- `remove` shifts remaining descriptors, decrements length, and zeroes the
  vacated descriptor slot; backing bytes are untouched.
- A list may contain borrowed parameter descriptors or parameter-derived
  views because List of Text cannot outlive the invocation (it cannot be
  returned/passed/global). A local stack `join`/`text_of` value may be
  inserted when constructed in straight-line code; construction instructions
  inside a loop are rejected (`storage-escape`) because their entry-block
  buffer is reused across iterations (descriptor aliasing).

## Cleanup

Bounded `collection.detach`/`release` for List of Text is a no-op for local
bounded slots in both backends; no legacy retain/release or heap calls are
emitted. The caller/owner of backing bytes remains responsible for them.

## Limits

No List of Text parameters/returns, globals, nesting, or user list copy; no
reference-counted/destructor semantics; conservative origin union (see
`list-element-provenance-0.19.md`).
