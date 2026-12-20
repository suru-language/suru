# SURU 0.9 Self-Hosted Pipeline

Status: released (0.9.0, M1 through M14 complete). This document defines the stage
contracts for the integrated self-hosted compiler. Stages that are still
prototypes are marked as such; nothing here claims full self-hosting.

## 1. Pipeline

```
source files
   |
   v
[modules]  resolve `use`/`share`, build the merged AST in dependency order
   |
   v
[lexer]    source text -> token list
   |
   v
[parser]   tokens -> AST
   |
   v
[semantic] AST -> typed references, semantic error state
   |
   v
[ir]       AST + semantic results -> structured IR
   |
   v
[verify]   IR -> accept / reject with a canonical error class
   |
   v
[optimize] IR -> optimized IR (O1 only)
   |
   v
[verify]   optimized IR -> accept / reject
   |
   v
[sir]      IR -> SIR 1 text interchange
   |
   v
backend    SIR 1 (or in-process IR) -> LLVM -> native object
```

The C compiler remains the reference implementation for every stage. Each SURU
stage is differentially tested against the C stage on a shared corpus.

## 2. Stage inputs and outputs

| Stage | Input | Output | Trust |
|---|---|---|---|
| modules | entry path (+ filesystem or corpus registry) | merged AST, module order | only on success |
| lexer | source text | tokens | only on success |
| parser | tokens | AST | only on success |
| semantic | AST | reference records, semantic state | only on success |
| ir | AST + semantic results | IR module | only on success |
| verify | IR module | `ok` or error class | read-only |
| optimize | IR module | IR module | only on success |
| sir | IR module | SIR 1 text | only on success |
| backend | SIR 1 / IR | object file, executable | only on success |

## 3. Status contract

Every stage reports a status class and an exit code. The shared state lives in
`compiler/selfhost/semantic/error_state.suru`:

```
stage_status     one of the classes below
stage_name       the stage that last set the status
stage_exit_code  0 for success, nonzero for a failed stage
```

Classes:

| Class | Meaning | Exit |
|---|---|---|
| `ok` | stage succeeded | 0 |
| `ok_warnings` | succeeded with non-fatal diagnostics | 0 |
| `invalid_source` | lex/parse/module failure | 1 |
| `semantic_failure` | semantic analysis rejected the program | 1 |
| `ir_failure` | IR construction failed | 3 |
| `verify_failure` | the verifier rejected the IR | 3 |
| `optimize_failure` | an optimizer pass failed | 4 |
| `backend_failure` | backend or SIR handoff failed | 5 |
| `resource_failure` | allocation or I/O failure | 5 |

`stage_ok` is true only for `ok` and `ok_warnings`.

## 4. Failure semantics

- **A failed stage's output is not trusted.** No later stage may read it. The
  driver stops at the first failure and reports that stage's class and exit
  code.
- Stage functions return normally with a failed status; they do not call
  `fail_with` themselves. The driver converts a failed status into a
  `fail_with` call so that every failure has one exit path.
- The C reference stages use the same classes through the differential
  harnesses (`SEMERR <class>`, verifier error strings).
- Canonical output (AST records, semantic records, IR text, SIR text) is
  deterministic: maps are never iterated for output; only `List` order is used.

## 5. Module loading modes

`compiler/selfhost/semantic/modules.suru` supports two resolution modes with
identical qualification, privacy, import-once, dependency post-order, and
single-file semantics:

| Mode | Registry | Path rule | Used by |
|---|---|---|---|
| corpus | harness-supplied stem → path | registry lookup only | `check-selfhost-{semantic,ir}.sh` |
| real (`--real`) | registered on demand | `<dir>/<stem>.suru`, `file_exists` first | `--real` driver mode, `check-selfhost-real.sh` |

Real mode details:

- `mod_register_dir` builds the path from the importing file's directory
  (`""`/`"."` both mean the current directory) plus the `use` stem plus
  `.suru`. The entry file is registered under its own stem before loading.
- `file_exists` runs before `read_text`, so a missing module is a defined
  class instead of a `read_text` trap.
- Loader failures set `mod_failed` in addition to `sem_failed`; `mod_failed`
  is per-file state cleared by `mod_load_reset`. This keeps one file's loader
  error from being reported as `SEMERR parse` for later corpus files.
- Loader classes (all reported as `SEMERR parse` by the semantic driver and
  `ERROR parse` by the IR driver, matching the C reference stream contract):
  `missing_module`, `module_parse`, `import_cycle`, `duplicate_import`,
  `unknown_module`, `unimported_module`, `private_access`.
- Real-mode fixtures must have a file stem equal to the `use` stem; registry
  fixtures that intentionally differ (for example `mod_mid.suru` with
  `use m_mid`) do not resolve on disk.

## 6. Integrated driver CLI (M9)

`compiler/selfhost/driver/main.suru` (built from `units.driver.manifest`, the
union of the stage libraries) orchestrates the whole pipeline for one entry
file:

```
<driver> <file.suru> [--emit=ast|sem|ir|ir-verified|optimized|sir] [-O0|-O1]
```

Defaults: `--emit=sir`, `-O0`.

| `--emit` | Output | Reference |
|---|---|---|
| `ast` | `FILE <path>` + `OK <sexpr>` / `ERROR <line> <col>` | `c_parser_dump` |
| `sem` | `FILE <path>` + `REF ...` / `SEMERR <class>` | `c_semantic_dump` |
| `ir` | canonical IR dump (optimized at `-O1`) | `suru ir` / `suru ir --optimized` |
| `ir-verified` | identical to `ir` (verify is explicit) | `--emit=ir` |
| `optimized` | optimized IR dump | `suru ir --optimized` |
| `sir` | SIR 1 text | `suru sir-build` |

The differential modes reproduce the C reference stream contract
byte-for-byte: a diagnosed source/semantic/verify failure prints the
reference's error record to stdout and exits `0`, so the harness can diff
against `c_parser_dump`, `c_semantic_dump`, and `suru ir`. The `sir` mode is
the production handoff: a diagnosed failure calls `fail_with` with the stage
exit code and a one-line class on stderr, and no later stage runs.

Exit codes (production `sir` mode and usage):

| Class / case | Exit |
|---|---|
| usage error / unknown emit mode | 2 |
| `invalid_source` (module/lex/parse) | 1 |
| `semantic_failure` | 1 |
| `verify_failure` | 3 |
| success | 0 |

`scripts/check-selfhost-driver.sh` (CTest `selfhost_driver`) checks every
mode against the C reference over the shared corpora plus determinism and the
`sir` failure contract.

## 7. What is implemented in 0.9.0 so far

- The four process builtins (arguments, exit, file test) end to end: runtime,
  backend entry, IR ops, verifier rules, optimizer effect classification, C and
  SURU semantic checks, C and SURU tests.
- The stage status contract above, in `error_state.suru`.
- Directory-relative (`--real`) module loading in the self-hosted semantic and
  IR frontends, with defined classes for missing modules, cycles, duplicate
  imports, unknown modules, unimported modules, and private access.
- Self-hosted lexer, parser, semantic analyzer, IR prototype, verifier,
  optimizer, and SIR writer/reader remain byte-identical to the C reference
  over their corpora, now including the process builtins, real-mode module
  graphs, and the integrated driver (`--emit=ast|sem|ir|ir-verified|optimized|sir`).
- The integrated driver (M9) runs the whole pipeline with real module loading
  and emits every artifact; see section 6.

Deferred to later 0.9.0 milestones: the native `suru sir-build` front end is
done; remaining work is the M10-M14 hardening, documentation, and release
milestones.

## 8. Ownership (compiler structures)

Stage data is owned by the stage that creates it and released at the end of
that stage or handed to the next stage with a clear owner:

| Structure | Owner | Released |
|---|---|---|
| source buffers | modules stage | after the merged AST is built |
| module records | modules stage | at driver shutdown |
| token list | lexer | after parsing |
| AST arena | parser | after IR construction |
| semantic store | semantic | after IR construction |
| IR module | ir | after SIR/backend handoff |
| optimizer worklists | optimize | at the end of the pass |
| SIR buffer | sir | after the backend consumes it |

The IR module owns its functions and blocks (freed by `ir_free`) plus the
program-scope globals table: `ir_free` releases every global's `slot` and
`name` and the `globals` array. The SIR reader (`compiler/src/sir/sir.c`)
allocates the globals table it fills into a module, so `ir_free` is the single
owner of that memory.

The runtime's `SURU_RUNTIME_LEAK_CHECK` and the sanitizer suite are the
authority for ownership errors; see `docs/decisions/2026-12-12_memory-management.md`.

## 9. Memory / sanitizer verification (M11)

- `SURU_RUNTIME_LEAK_CHECK=1` over the integrated driver's `--emit=ast|sem|ir|
  optimized|sir` runs on the shared corpora reports **zero** live allocations
  at shutdown (no leaks in the SURU-compiled pipeline).
- `tests/selfhost/c_sir_sanitized.c` (CTest `sir_sanitized`) builds the C SIR
  adapter + verifier + optimizer with ASan+UBSan and processes every checked-in
  SIR file (`tests/selfhost/sir_valid/*.sir` + `tests/selfhost/sir_invalid/*.sir`):
  `sir_read_file` -> `ir_verify` -> `ir_free` on each, asserting valid files
  read+verify cleanly and invalid files are rejected. This is what surfaced and
  fixed the missing-globals-free in `ir_free`.
- The runtime's own ASan+UBSan coverage lives in `runtime_memory` (CTest).
