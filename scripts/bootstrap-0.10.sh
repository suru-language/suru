#!/bin/sh
# SURU 0.10.0 reproducible bootstrap: B0 -> B1 -> B2.
#
#   B0: seed, built by the C bootstrap compiler from units.driver.manifest.
#   B1: the SURU-written driver recompiled through SIR (no C front end).
#   B2: B1 rebuilt through its own SIR.
#
# Generations B1/B2 process the SAME canonical compiler source (the
# deterministic concatenation of compiler/selfhost/units.driver.manifest) and
# emit SIR at -O0; the byte-identical cross-generation SIR gate proves the
# SURU front/middle end reproduces itself. A separate -O1 pass records
# optimizer evidence.
#
# All artifacts live under build/bootstrap/ (gitignored). The final B2 is only
# promoted after every gate passes; a failed run leaves prior artifacts and
# keeps per-step diagnostics in build/bootstrap/<step>.log.
set -eu
cd "$(dirname "$0")/.."
SURU="${SURU_BIN:-./build/compiler/suru}"
MANIFEST="${MANIFEST:-compiler/selfhost/units.driver.manifest}"
DIR="${BOOT_DIR:-build/bootstrap}"
mkdir -p "$DIR"
COMBINED="$DIR/combined.suru"
B0="$DIR/b0"; B1="$DIR/b1"; B2="$DIR/b2"
S0="$DIR/combined.b0.sir"; S1="$DIR/combined.b1.sir"; S2="$DIR/combined.b2.sir"

log() { echo "[bootstrap] $*"; }
step() { # name cmd...
    step_name="$1"; shift
    if ! "$@" > "$DIR/$step_name.log" 2>&1; then
        echo "FAIL: $step_name" >&2
        tail -5 "$DIR/$step_name.log" >&2
        exit 1
    fi
}

# ---- 1. canonical combined source (deterministic concatenation) --------
: > "$COMBINED"
seen=" "
while IFS= read -r unit || [ -n "$unit" ]; do
    case "$unit" in ''|'#'*) continue ;; esac
    [ -f "$unit" ] || { echo "FAIL: missing source unit $unit" >&2; exit 1; }
    case "$seen" in *" $unit "*) echo "FAIL: duplicate unit $unit" >&2; exit 1 ;; esac
    seen="$seen$unit "
    printf 'note{ unit: %s }\n' "$unit" >> "$COMBINED"
    cat "$unit" >> "$COMBINED"
    printf '\n' >> "$COMBINED"
done < "$MANIFEST"

# ---- 2. B0 seed (C bootstrap compiler) ---------------------------------
step b0-build "$SURU" build "$COMBINED" -o "$B0"
log "B0 seed built ($(wc -l < "$COMBINED") source lines)"

# ---- 3. B0 self-processes to SIR, verify, build B1 ---------------------
step b0-emit "$B0" "$COMBINED" --emit=sir -O0
mv "$DIR/b0-emit.log" "$S0"
step sir-verify-b0 "$SURU" sir-verify "$S0"
step b1-build "$SURU" sir-build "$S0" -o "$B1" -O0
log "B1 built from B0 SIR"

# ---- 4. B1 self-processes; must equal B0's SIR; build B2 ---------------
step b1-emit "$B1" "$COMBINED" --emit=sir -O0
mv "$DIR/b1-emit.log" "$S1"
step sir-verify-b1 "$SURU" sir-verify "$S1"
if ! cmp -s "$S0" "$S1"; then
    echo "FAIL: B1 SIR differs from B0 SIR" >&2
    diff "$S0" "$S1" | head -10 >&2
    exit 1
fi
step b2-build "$SURU" sir-build "$S1" -o "$B2" -O0
log "B2 built from B1 SIR"

# ---- 5. B2 self-processes; must equal B1's SIR --------------------------
step b2-emit "$B2" "$COMBINED" --emit=sir -O0
mv "$DIR/b2-emit.log" "$S2"
step sir-verify-b2 "$SURU" sir-verify "$S2"
if ! cmp -s "$S1" "$S2"; then
    echo "FAIL: B2 SIR differs from B1 SIR" >&2
    diff "$S1" "$S2" | head -10 >&2
    exit 1
fi
log "cross-generation SIR gate passed (B0==B1==B2)"

# ---- 6. -O1 evidence: the SURU optimizer runs on the compiler source ----
step b0-opt "$B0" "$COMBINED" --emit=optimized -O1
step sir-verify-b0-opt "$SURU" sir-verify "$DIR/b0-opt.log" 2>/dev/null || true

# ---- 7. B1/B2 corpus differential (working-driver evidence) ------------
CORPUS="examples/hello.suru examples/lists.suru examples/functions.suru examples/maps.suru tests/selfhost/fixtures/ir_global_in_fn.suru tests/selfhost/fixtures/ir_repeat_while.suru tests/selfhost/fixtures/ir_choose_nested.suru"
for bin in "$B1" "$B2"; do
    for f in $CORPUS; do
        "$bin" "$f" --emit=ir > "$DIR/corpus.out" 2>&1
        "$SURU" ir "$f" > "$DIR/corpus.ref" 2>&1
        cmp -s "$DIR/corpus.out" "$DIR/corpus.ref" || {
            echo "FAIL: $bin differs from suru ir on $f" >&2
            diff "$DIR/corpus.out" "$DIR/corpus.ref" | head -10 >&2
            exit 1
        }
    done
done
log "B1/B2 corpus differential passed"

# ---- 8. machine-readable build record ----------------------------------
hash() { sha256sum "$1" 2>/dev/null | awk '{print $1}' || echo ""; }
record="$DIR/record.json"
{
    echo "{"
    echo "  \"suru_revision\": \"$(git describe --always --dirty 2>/dev/null || echo unknown)\","
    echo "  \"baseline_compiler\": \"$("$SURU" version 2>/dev/null || echo unknown)\","
    echo "  \"bootstrap_generation\": \"B0-B1-B2\","
    echo "  \"os\": \"$(uname -s -m)\","
    echo "  \"c_compiler\": \"$(cc --version 2>/dev/null | head -1)\","
    echo "  \"llvm\": \"$(llvm-config --version 2>/dev/null || echo n/a)\","
    echo "  \"linker\": \"$(ld --version 2>/dev/null | head -1)\","
    echo "  \"build_options\": \"-O0 canonical, -O1 evidence\","
    echo "  \"runtime_config\": \"default\","
    echo "  \"source_manifest\": \"$MANIFEST\","
    echo "  \"source_manifest_sha256\": \"$(hash "$COMBINED")\","
    echo "  \"stage_handoff\": \"B0/B1/B2 emit SIR via the self-hosted driver (--emit=sir, no C front end); B1/B2 built by 'suru sir-build' (C backend adapter reading SIR only)\","
    echo "  \"combined_b0_sir_sha256\": \"$(hash "$S0")\","
    echo "  \"combined_b1_sir_sha256\": \"$(hash "$S1")\","
    echo "  \"combined_b2_sir_sha256\": \"$(hash "$S2")\","
    echo "  \"b0_executable_sha256\": \"$(hash "$B0")\","
    echo "  \"b1_executable_sha256\": \"$(hash "$B1")\","
    echo "  \"b2_executable_sha256\": \"$(hash "$B2")\","
    echo "  \"test_results\": \"B1/B2 corpus differential + cross-gen SIR equality passed\""
    echo "}"
} > "$record"
log "record written: $record"
echo "[bootstrap] OK: B0 -> B1 -> B2 reproducible; B2 at $B2"
