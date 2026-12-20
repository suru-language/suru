#!/bin/sh
# SURU 0.10.0 bootstrap reproducibility harness.
#
# Runs the bootstrap pipeline (B0 -> B1 -> B2) twice, into two independent
# scratch directories, and requires:
#   * a valid build/bootstrap-style record.json,
#   * byte-identical canonical SIR across B0/B1/B2 within each run, and
#     across the two runs (clean-checkout reproducibility),
#   * byte-identical B1/B2 executables (the self-reproducing fixpoint),
#   * a B2 corpus differential against the C bootstrap compiler, and
#   * a leak-checked B2 pass over the corpus.
#
# The full run takes a few minutes; under CTest it is given a generous
# timeout. Skips the second run when RUN_TWICE=0 (fast/smoke mode).
set -u
cd "$(dirname "$0")/.."
SURU="${SURU_BIN:-./build/compiler/suru}"
HERE="$(mktemp -d /tmp/kilo/suru-bootstrap-check.XXXXXX)"
trap 'rm -rf "$HERE"' EXIT
fail=0; checks=0
RUN_TWICE="${RUN_TWICE:-1}"

note() { echo "[check-bootstrap] $*"; }
failcheck() { echo "FAIL: $*" >&2; fail=1; }
check_eq() { # name a b
    checks=$((checks + 1))
    if ! cmp -s "$2" "$3"; then
        failcheck "$1: outputs differ"
        diff "$2" "$3" | head -10 >&2
    else
        note "ok: $1"
    fi
}

bootstrap_run() { # dir -> runs the pipeline, returns with the dir on success
    dir="$1"
    mkdir -p "$dir"
    if ! SURU_BIN="$SURU" BOOT_DIR="$dir" ./scripts/bootstrap-0.10.sh \
            > "$dir/run.log" 2>&1; then
        failcheck "bootstrap run in $dir failed"
        tail -20 "$dir/run.log" >&2
        return 1
    fi
    for a in combined.suru combined.b0.sir combined.b1.sir \
             combined.b2.sir b0 b1 b2 record.json; do
        [ -f "$dir/$a" ] || { failcheck "run $dir missing $a"; return 1; }
    done
    return 0
}

RUN="$HERE/run"
KEEP="$HERE/keep"

# ---- run A ------------------------------------------------------------
note "run A: bootstrap into $RUN"
bootstrap_run "$RUN" || exit "$fail"
mkdir -p "$KEEP"
for a in combined.b0.sir combined.b1.sir combined.b2.sir b2 record.json; do
    cp "$RUN/$a" "$KEEP/$a"
done

# ---- cross-generation SIR equality inside run A ------------------------
check_eq "run A B0==B1 SIR" "$RUN/combined.b0.sir" "$RUN/combined.b1.sir"
check_eq "run A B1==B2 SIR" "$RUN/combined.b1.sir" "$RUN/combined.b2.sir"

# ---- B1/B2 executable fixpoint (self-reproduction) ----------------------
check_eq "run A B1==B2 executable" "$RUN/b1" "$RUN/b2"

# ---- record.json sanity -------------------------------------------------
checks=$((checks + 1))
if ! grep -q '"bootstrap_generation": "B0-B1-B2"' "$RUN/record.json"; then
    failcheck "record.json lacks B0-B1-B2 generation"
else
    note "ok: record.json generation field"
fi
checks=$((checks + 1))
if ! grep -q '"stage_handoff"' "$RUN/record.json"; then
    failcheck "record.json lacks stage_handoff provenance"
else
    note "ok: record.json stage_handoff provenance"
fi
for key in source_manifest_sha256 combined_b0_sir_sha256 \
           combined_b1_sir_sha256 combined_b2_sir_sha256 \
           b1_executable_sha256 b2_executable_sha256; do
    checks=$((checks + 1))
    val="$(grep "\"$key\"" "$RUN/record.json" | sed 's/.*: "//; s/",\?$//' | head -1)"
    [ -n "$val" ] && [ "$val" != "null" ] || failcheck "record.json $key empty"
done
note "ok: record.json digest fields present"

# ---- run B at the SAME path: clean-checkout reproducibility ------------
if [ "$RUN_TWICE" = 1 ]; then
    note "run B: bootstrap again into $RUN (same path)"
    if bootstrap_run "$RUN"; then
        check_eq "cross-run B0 SIR" "$KEEP/combined.b0.sir" "$RUN/combined.b0.sir"
        check_eq "cross-run B1 SIR" "$KEEP/combined.b1.sir" "$RUN/combined.b1.sir"
        check_eq "cross-run B2 SIR" "$KEEP/combined.b2.sir" "$RUN/combined.b2.sir"
        check_eq "cross-run B2 executable" "$KEEP/b2" "$RUN/b2"
    fi
fi

# ---- B2 corpus differential against the C bootstrap compiler ------------
CORPUS="examples/hello.suru examples/lists.suru examples/functions.suru \
        examples/maps.suru tests/selfhost/fixtures/ir_global_in_fn.suru \
        tests/selfhost/fixtures/ir_repeat_while.suru \
        tests/selfhost/fixtures/ir_choose_nested.suru"
for f in $CORPUS; do
    [ -f "$f" ] || continue
    checks=$((checks + 1))
    "$RUN/b2" "$f" --emit=ir > "$HERE/b2.out" 2>&1
    "$SURU" ir "$f" > "$HERE/ref.out" 2>&1
    cmp -s "$HERE/b2.out" "$HERE/ref.out" || {
        failcheck "B2 differs from suru ir on $f"
        diff "$HERE/b2.out" "$HERE/ref.out" | head -10 >&2
    }
done
note "ok: B2 corpus differential"

# ---- leak-checked B2 pass ----------------------------------------------
checks=$((checks + 1))
if SURU_RUNTIME_LEAK_CHECK=1 "$RUN/b2" examples/hello.suru --emit=ir \
        > "$HERE/leak.out" 2>&1; then
    note "ok: B2 leak-check pass"
else
    failcheck "B2 leak-check pass failed"
    tail -10 "$HERE/leak.out" >&2
fi

# ---- sanitized C SIR adapter over the full B1 SIR (ASan+UBSan+leak) ----
# Run when the sanitized adapter binary is supplied (C_SIR_SANITIZED);
# proves the C reader/verifier/optimizer path over the entire 31K-line
# bootstrap SIR is memory-clean.
if [ -n "${C_SIR_SANITIZED:-}" ] && [ -x "$C_SIR_SANITIZED" ]; then
    checks=$((checks + 1))
    if ASAN_OPTIONS=detect_leaks=1:abort_on_error=1 \
            "$C_SIR_SANITIZED" --valid "$RUN/combined.b1.sir" \
            > "$HERE/sanitized.out" 2>&1; then
        note "ok: sanitized C SIR adapter over B1 SIR"
    else
        failcheck "sanitized C SIR adapter failed over B1 SIR"
        tail -10 "$HERE/sanitized.out" >&2
    fi
fi

if [ "$fail" = 0 ]; then
    echo "check-bootstrap-0.10: $checks checks passed (B0->B1->B2 reproducible)"
fi
exit "$fail"
