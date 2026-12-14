# SURU 0.6 — Feature Matrix

Labels: **Implemented** · **Partial** · **Designed** · **Deferred**

## Implemented

| Feature | Syntax | Notes |
|---------|--------|-------|
| Set union | `invoke union using a, b` | New set, deterministic order |
| Set intersection | `invoke intersection using a, b` | First set's order |
| Set difference | `invoke difference using a, b` | First set's order |
| Text code-point access | `invoke at using t, i` | One code point, checked |
| Text gather | `invoke gather using parts` | `List of Text` → one allocation |
| File text input | `invoke read_text using path` | UTF-8 validated, checked |
| Sorted set view | `invoke sorted using s` | Int/Bool/Text only |
| Sorted map keys | `invoke sorted_keys using m` | Int/Bool/Text keys |
| Length folding | `-O1` | Literal Text/collection lengths |
| Constant set algebra folding | `-O1` | Literal set operands |
| Self-hosted lexer | `compiler/selfhost/lexer` | Differential-tested against C |

## Partial

| Feature | Status |
|---------|--------|
| Self-hosted parser | Deferred: not implemented in 0.6 |
| Module/import syntax | Designed only (`modules-design-0.6.md`) |

## Deferred

- Modules/imports, package tooling.
- Sorted views of nested values; sorting map values.
- Mutable text builder type (List of Text + gather is the supported form).
- User-defined structures, generics, concurrency.
- Full self-hosting.

## Rules summary

- Set algebra requires identical operand types and returns a new set.
- `gather` accepts only `List of Text`.
- Sorted views support `Int`, `Bool`, and `Text`; nested values are rejected.
- Insertion order remains the default display and iteration order.
- Reserved words add `union`, `intersection`, `difference`, `gather`,
  `read_text`, `sorted`, `sorted_keys`.
