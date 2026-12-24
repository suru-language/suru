# SURU Language and Runtime Specification - Version 0.13

Status: 0.13.0 implementation complete; release tag pending explicit approval.
This document records the 0.13 delta; 0.2-0.12 language semantics remain
unchanged (see `spec-0.12.md` and predecessors).

## 1. Language surface

No syntax, type, module, SIR 1, or optimization semantics change in 0.13.
Existing builtins keep their contracts. Runtime implementation layering is
behind the unchanged public C ABI `runtime/suru_runtime.h` (interface 0.5, 84
declarations).

## 2. Runtime behavior highlighted in 0.13

### 2.1 `at` on Text

`invoke at using t, index` returns a new one-code-point Text at zero-based
code-point index `index`. Errors and exact messages are unchanged:

- null: `at on a null text`;
- negative: `text index <index> is negative`;
- malformed UTF-8 encountered before or at the target:
  `text is not valid UTF-8`;
- past the end: `text index <index> out of range for text of length <cp_len>`.

UTF-8 validation is lazy: malformed bytes after the target code point are not
inspected when a match is found first. In the mixed runtime archive the C
bridge prevalidates this exact success domain and uses the SURU
implementation (`suru_rt_text_at`); all errors use the C reference
(`suru_ref_text_at`) for identical diagnostics.

### 2.2 Sorted views

`sorted` on a Set returns a new List ordered ascending: Int numeric, Bool
false before true, Text by raw UTF-8 bytes (lexicographic). The source set is
unchanged. In 0.13 the mixed archive uses SURU implementations
(`suru_rt_set_sorted_int`, `suru_rt_set_sorted_bool`) for Int and Bool sets.
Text sets and non-orderable/nested kinds use the C reference fallback,
preserving byte ordering and the C behavior that empty/singleton
non-orderable sets succeed while larger ones report
`sorted view requires Int, Bool, or Text`.

`sorted_keys` on a Map remains C reference in 0.13; keys are ordered by the
same rules and unsupported/mixed kinds report the same diagnostics. Map
iteration for typed SURU code would require per-value-kind specializations,
so this function is deliberately deferred (see
`runtime-migration-0.13.md`).

### 2.3 Text gather

`gather` on List of Text concatenates parts into a new Text. It remains C
reference in 0.13: null list parts count as length 0, an empty list yields
empty Text, and no UTF-8 validation is performed. Deferred migration reason:
existing SURU runtime units use the `gather` builtin, which lowers to public
`suru_text_gather`; migrating it would create bridge re-entry without a
non-migrated concatenation primitive.

### 2.4 Structural equality

Public `suru_equal_int`, `suru_equal_bool`, and `suru_equal_ref` keep exact
0.12 C semantics (documented in `runtime-migration-0.13.md` §3):

- Int numeric equality;
- Bool truth equality `(a != 0) == (b != 0)`;
- `suru_equal_ref(kind, a, b)` ignores `kind`; identity fast path makes
  `a == b` true (including both NULL); null/kind mismatch false;
- Text raw bytes equality (no UTF-8 validation/Unicode normalization);
- List ordered element-wise equality;
- Set unordered membership equality;
- Map unordered key-to-value association equality;
- nested values recurse structurally; shared/aliased children compare by
  value; cycles are not constructible in the finite SURU type system. Direct
  C API callers can construct cyclic graphs, but these are outside the
  supported value model and equality has no cycle detector.

Equality remains C reference in 0.13; no public signature changed.

## 3. Archives and layering

Runtime archives and public ABI rules are unchanged from 0.12 except the
expanded migrated subset. C-only remains the reference; mixed dispatches
through `runtime/runtime_bridge.c`. Every migrated symbol has bridge
validation/fallback documented in `runtime-migration-0.13.md`; ownership
rules are in `runtime-ownership-0.13.md`; ABI details in
`runtime-abi-compatibility-0.13.md`.

## 4. Version

`compiler/src/main.c` reports `suru 0.13.0`.
