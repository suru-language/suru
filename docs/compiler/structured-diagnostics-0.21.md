# Canonical Structured Diagnostics - Version 0.21

Status: implemented slice in C and SURU bounded verifiers.

- Detail capture: C `BndCtx` stores current function/line/op/variable set
  before each instruction (`bnd_ctx_site`) and snapshots them on first
  `bnd_fail` (`bnd_ctx_detail`); SURU sets `vfy_line`/`vfy_op`/`vfy_variable`
  via `vfy_set_site` before instruction processing and resets them per
  function. Unavailable fields render as `-`; control characters are
  sanitized so a detail line cannot split.
- Canonical single-line format:
  `verify_failure class=<class> function=<function> line=<line> op=<op> variable=<name>`.
  Default `verify_failure` (SURU) and default C error messages/exit codes are
  unchanged; C opts in with `suru build|run --diagnostics=structured`, the
  self-hosted driver with `--diagnostics=structured`.
- C exposes `ir_bounded_verify_diag` and `ir_last_verify_detail`; C and SURU
  emit identical detail lines for the same fixture/source location (harness
  `check_diag_parity`).
- Self-hosted lowering attaches internal source `line` metadata to
  instruction records (ignored by canonical IR render and SIR 1, which still
  omits line); C lowering defaults instruction lines from AST
  statement/expression/function lines.
- Non-bounded diagnostics and classes are unchanged.
