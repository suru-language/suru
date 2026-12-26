# SURU Specification - Version 0.17

Status: release 0.17.0. Source syntax/keywords, type semantics, SIR 1,
legacy public runtime ABI 0.5 (84 symbols) and default legacy execution are
unchanged. Bounded Text is an opt-in (`--bounded`) strict slice extension.

## 0.17 delta

- Bounded `Text` values with no heap object and no reference counting, backed
  by an internal descriptor `{bytes, byte_len, scalar_len, capacity, kind}`
  (40 bytes, alignment 8; kinds `1=static literal`, `2=stack-owned`,
  `3=view`). Descriptors live only in compiler-generated/compiler-internal
  storage; source syntax is unchanged.
- Static read-only Text literals: each distinct literal's exact UTF-8 bytes
  are emitted once as a read-only constant with an explicit byte length (not
  NUL-terminated dependence) and a static descriptor (`capacity=0, kind=1`);
  repeated references share the same static descriptor/bytes. Literals are
  validated as strict UTF-8 at compile time (overlong, surrogate, > U+10FFFF,
  truncated and bad-continuation sequences rejected; `invalid-utf8-literal`).
- Local immutable/mutable `Text` bindings (`hold`/`vary`, `set t to ...`)
  among supported bounded Text values; an immutable module-level `hold`
  `Text` global may only be initialized from a static literal. Mutable Text
  globals are rejected (`bounded-unsupported`).
- Unicode scalar `length` (descriptor `scalar_len`) distinct from byte length;
  Unicode scalar `at` (`invoke at using t, i`) yielding a non-owning
  one-scalar view; `repeat each` Text iteration in scalar order over
  non-owning views; `show` writing exact bytes + newline; Text equality
  (`is` / `differs from`) by byte length and raw bytes.
- Bounded `join` of two bounded Texts and Int/Bool `text_of` construction into
  compiler-inferred fixed-capacity stack buffers (`join` = checked sum of
  operand maximum byte bounds, Int = 20, Bool = 5, view = 4, literal = exact
  bytes; `text-capacity-unknown` / `text-capacity-overflow` on unknown or
  overflowing bounds). Stack frame bytes are charged against the shared
  `--bounded-stack-limit` (default 1 MiB); failure is deterministic and
  preserves prior values (`text-buffer-exhausted`, `text index out of range`,
  `invalid UTF-8 text`, `invalid text descriptor/view`).
- Provenance/lifetime/escape verification for bounded Text storage/views
  (static vs stack vs derived view, scope/CFG/loops/early exits, function
  boundaries); returning Text or escaping stack/view Text to globals/unsupported
  storage is rejected (`storage-escape`); Text function parameters are
  rejected (`bounded-unsupported`).
- C reference and SURU-written LLVM backends both lower the bounded Text slice;
  the strict path uses only the bounded runtime archive (no legacy
  `suru_text_*`/retain/release or malloc/calloc/realloc/free).
- C/SURU verifier class and state parity extended (self-referential capacity
  growth `text-capacity-unknown`, stack-limit boundaries, structured SURU
  diagnostics, verifier OOM fail-closed on Text paths); generic SURU
  dominance computation fixed to ignore unreachable predecessors (matching C)
  so `leave repeat` loops verify.

## Supported bounded Text subset (allocation-free)

`text{...}` literals (empty, ASCII, 2/3/4-byte UTF-8), local Text bindings
and literal-to-literal rebinding, immutable literal Text globals, scalar
`length`, scalar `at` views, `repeat each` iteration (including `skip
repeat`/`leave repeat`), `show`, `is`/`differs from`, two-operand `join`,
Int/Bool `text_of`, and the compiler-internal byte-length/char-at-byte/
advance helpers used by iteration.

## Unsupported / deferred in bounded mode (rejected, never legacy fallback)

Text function parameters/returns (beyond the scalar-only 0.17 subset),
mutable Text globals, Text stored in collections (List/Map/Set of Text,
`gather`, `sorted`, `sorted_keys`, nested Text collections), unbounded
`read_text`/process/argv Text, dynamic capacity growth
(`set t to join(t, ...)` self-referential growth), `char_code` on bounded
Text unless audited no-heap (deferred), arbitrary runtime capacity growth,
source-level capacity/region/borrow syntax, and SIR 2 input (bounded Text
metadata is compiler-internal; bounded mode requires `.suru` source because
SIR 1 lacks provenance metadata).

## Scope boundaries

Implemented allocation-free strict subset: 0.16 bounded List of Int/Bool,
static Int/Bool globals, and bounded Text as described above; bounded `show`
Int/Bool/Text. Deferred/rejected: Map/Set/nested/List of Text, Text
parameters/returns, caller-region source values, user capacity/region syntax,
SIR 2, full interprocedural borrow/lifetime inference, `char_code` on bounded
Text. Not guaranteed: formal proof, complete memory safety/security,
allocation-free operation outside the implemented subset, legacy runtime
safety, elimination of C/platform/bootstrap/LLVM. See `docs/safety/*-0.17.md`,
`docs/compiler/*-0.17.md`, `docs/runtime/*-0.17.md`, and the final report.
