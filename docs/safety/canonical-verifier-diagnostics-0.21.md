# Canonical Verifier Diagnostics - Version 0.21

Status: implemented slice. Bounded verifier failures carry a stable
single-line diagnostic detail record in C (`BndCtx`) and SURU
(`verify_model`/ownership site state).

## Detail fields

`class`, `function`, `line`, `op`, `variable` are captured at the failing
instruction/site:

- class: existing bounded error class string unchanged.
- function: current function name when known, otherwise `-`.
- line: source line when available (C IR line / self-hosted internal record
  line), otherwise `-`.
- op: canonical opcode name (e.g. `map.sorted_keys`, `store`, `ret`, `load`),
  otherwise `-`.
- variable: target slot/global or destination temp (`%tN`), otherwise `-`.

Unavailable fields render `-`. Control characters are replaced with `?` so a
diagnostic never splits into multiple lines.

## Formats and compatibility

- C default CLI output and exit codes are unchanged (`<path>: IR verification
  failed: <message>`; build failure exit 1).
- C opt-in `suru build|run --diagnostics=structured` prints
  `verify_failure class=<c> function=<f> line=<l> op=<op> variable=<var>`.
- Self-hosted driver `--diagnostics=structured` prints the same canonical
  line; default output remains exactly `verify_failure`.
- C and SURU produce identical detail lines for the same fixture/source
  location (verified by harness `check_diag_parity` over rejection fixtures).
- Ordinary non-bounded diagnostics and class names are unchanged.

## Self-hosted line metadata

Self-hosted IR lowering attaches an internal `line` field to each instruction
record from the AST statement/expression line; canonical IR rendering and
SIR 1 output deliberately ignore it (SIR 1 still omits line). Verifier site
state (`vfy_set_site`) is populated before instruction checks and reset per
function; C site state (`bnd_ctx_site`) is set before each instruction in the
static and CFG passes.
