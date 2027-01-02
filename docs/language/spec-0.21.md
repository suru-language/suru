# SURU Specification - Version 0.21

Status: release 0.21.0. Source syntax/keywords, type semantics, SIR 1, legacy
public runtime ABI 0.5 (84 symbols) and default legacy execution are
unchanged. Bounded `Map of Int to Int/Bool`, `Set of Int/Bool`, `List of
Text`, and Text/collection provenance remain an opt-in (`--bounded`) strict
slice extension.

## 0.21 delta

- `map.sorted_keys` is implemented in strict bounded mode for
  `Map of Int to Int` and `Map of Int to Bool`:
  - Result is a fresh bounded `List of Int` with capacity equal to the
    source Map capacity (`max(8, literal_pair_count)` for `map{...}` / typed
    empty maps; inferred capacity for loads/set algebra/`sorted`/nested
    `sorted_keys`), frame charge `16 + capacity*8`, and identity freshness
    recorded like `set.sorted`.
  - Keys are sorted ascending into a fresh List; the source Map is
    unchanged and remains usable. `list.at`/`length`/mutation operations on
    the sorted result use the ordinary bounded List of Int lowering.
  - Runtime: allocation-free
    `suru_bounded_map_try_sorted_keys` / `suru_bounded_map_sorted_keys`
    (insertion sort, validate-before-write, source preservation, invalid
    capacity / capacity exhaustion / invalid Bool flags preserved).
  - Rejections: non-scalar Map, Map parameter/return/global/nested forms,
    Text-valued maps, alias/escape of the source or result, unknown source
    provenance or capacity, and capacity overflow reuse the existing
    classes (`bounded-unsupported`, `unknown-storage`, `storage-escape`,
    `invalid-capacity`).
- Collection provenance state is explicit in C (`BndVal` states
  absent/present/maybe/unknown with up to 8 path-exclusive alternatives) and
  in SURU (`P@`/`M@`/`U` token encoding). Joins union alternatives up to the
  fixed cap of 8 and degrade to unknown beyond it; every read, mutation,
  snapshot freeze and equality checks all surviving alternatives. Path-exclusive
  branch/loop identities are accepted while genuinely conflicting/aliased
  identities still reject with existing classes.
- `List of Text` element origins add exact per-index tracking (up to 64
  elements) when length/index are statically known: constant `replace`
  clears the replaced element's contribution, `remove` clears/shifts later
  origins, `append` adds a new element; joins merge index-by-index when
  static lengths match, otherwise fall back to the conservative whole-list
  union. Existing List-of-Text escape checks are preserved (constant `at`
  remains whole-list for compatibility; dynamic indices and dynamic lengths
  fall back conservatively).
- Canonical structured diagnostics detail:
  - Class, function, source line, op name and variable/slot/temp identifier
    are captured for bounded verifier failures; unavailable fields are `-`.
  - C default messages/exit codes remain unchanged; the new opt-in
    `suru build/run --diagnostics=structured` (or emitted helper) prints one
    line: `verify_failure class=<class> function=<function> line=<line>
    op=<op> variable=<name>`.
  - The self-hosted driver's `--diagnostics=structured` emits the same
    canonical detail line; C and SURU details match for the same fixture at
    the same source location (control characters sanitized so a diagnostic
    never splits across lines). Default `verify_failure` output unchanged.
  - Self-hosted IR records carry an internal source line field used by
    diagnostics; canonical IR/SIR rendering and SIR 1 are unchanged.
- Both C reference (`compiler/src/ir/bounded.c`) and the SURU-written
  verifier (`compiler/selfhost/ownership/{escapes,borrowing,lifetimes}.suru`)
  implement the same rules; C and SURU LLVM backends lower `map.sorted_keys`;
  allocation-free `bounded_coll` gains the sorted-keys try/strict APIs with
  no new public ABI symbols or error codes.
- 0.20 behavior preserved (bounded Map/Set, List of Text, Text borrowing,
  scalar lists, globals).

## Not supported / deferred in bounded mode

Map/Set function parameters/returns/globals; nested Map/Set or Map/Set inside
List/Map/Set; Map/Set of Text or nested values; Map/Set copy/alias; mutation
during active iteration; `Set of Bool` with non-canonical values; dynamic
capacity growth; hashed lookup; `fail_with` in bounded mode; SIR 2. Bounded
mode still requires `.suru` source and rejects SIR input. Exact List of Text
per-index pruning is used for constant replace/remove/append origin updates;
constant `at` remains whole-list conservative to preserve existing checks.
`map.sorted_keys` of Bool-valued maps sorts Int keys only (keys are Int).

## Scope boundaries

Implemented allocation-free slice, not a formal proof: capacity inference is
static over expression origins, collection identities track at most 8
alternatives and exact List origins at most 64 elements, diagnostics reuse
existing bounded classes, and no full memory-safety claim is made. See
`docs/safety/*-0.21.md`, `docs/compiler/*-0.21.md`,
`docs/runtime/*-0.21.md`, the 0.21 ADR and the final report.
