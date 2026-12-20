# SURU 0.9 - Feature Matrix

Labels: **Implemented** - **Partial** - **Designed** - **Deferred**

## Implemented

| Feature | Syntax | Notes |
|---------|--------|-------|
| Argument count | `invoke argument_count using` | User arguments only; excludes the program path |
| Argument access | `invoke argument using i` | 0-based; out of range is a defined runtime error |
| Explicit failure | `invoke fail_with using code, message` | Flushes stdout, writes to stderr, exits `code`; statement only |
| File test | `invoke file_exists using path` | `Bool`; never traps |
| Process arguments in the runtime | - | `suru_runtime_set_args`, `suru_args_count`, `suru_arg_text` |
| Native entry arguments | - | Backend emits `main(i32, ptr)` and records argv at startup |
| Canonical IR for process builtins | - | `args.count`, `args.arg`, `fail_with`, `file.exists` |
| C semantic checks for process builtins | - | Arity/type, `fail_with` statement-only |
| SURU semantic checks for process builtins | - | Same classes as the C analyzer |
| SURU lexer/parser support | - | Four reserved words, builtin call names |
| SURU IR lowering for process builtins | - | Byte-identical canonical IR on the corpus |
| Stage status contract | - | `stage_status`/`stage_exit_code` in `error_state.suru` |
| SIR 1 interchange | - | Self-hosted writer + C/SURU readers (`docs/ir/sir-interchange-1.md`) |
| SIR CLI | - | `suru sir-dump` / `sir-verify` / `sir-build` |
| Native gate from SIR | - | All 54 corpus programs build from SIR at `-O0`/`-O1` and behave identically to `suru build` |
| Integrated driver | - | `--emit=ast\|sem\|ir\|ir-verified\|optimized\|sir`; differential parity with the C references, `sir` mode with stage exit codes |
| Sanitized C SIR adapter | - | ASan+UBSan target over valid + invalid SIR fixtures; `SURU_RUNTIME_LEAK_CHECK` clean |
| Self-hosted benchmark | - | `scripts/bench-selfhost.sh` -> `reports/bench-selfhost-0.9.md`; predictable-scaling gate |

## Partial

| Feature | Status |
|---------|--------|
| Integrated self-hosted driver | Builtins and stage contracts only; module loading, semantic-to-IR handoff, verifier, optimizer, and SIR are separate milestones |
| Self-hosted semantic analysis | Prototype matches the C analyzer over the corpus registry |
| Self-hosted IR construction | Prototype emits byte-identical canonical IR over the corpus |

## Deferred

- File writing, directory listing, environment variables, and stdin reading
- Structured exit handling (`choose` on an exit result) and error propagation
- Reading arguments as non-Text values (parsing lives in SURU code)

## Rules summary

- `argument_count`, `argument`, `fail_with`, and `file_exists` are reserved
  words and can no longer be used as identifiers.
- `fail_with` is statement-only; using it as a value is a compile error.
- `argument` out of range and a non-UTF-8 argument are defined runtime errors
  (stderr message, exit status 1).
- `file_exists` never traps: it reports `false` for anything it cannot open.
- Programs that do not use the new builtins keep their exact 0.8.0 behavior and
  canonical IR.
