#!/bin/sh
# Integrated pipeline determinism harness (0.9 M10).
#
# Builds the integrated driver once and runs every emit mode over its corpus
# twice, requiring byte-identical output. This is the stage-output
# determinism gate: canonical AST/semantic/IR/SIR output is a pure function
# of the input and never depends on map order or run-to-run state.
set -u
cd "$(dirname "$0")/.."
SURU="${SURU_BIN:-./build/compiler/suru}"
TMP="$(mktemp -d /tmp/kilo/suru-selfhost-pipeline.XXXXXX)"
trap 'rm -rf "$TMP"' EXIT
fail=0; checks=0

if ! SURU_BIN="$SURU" MANIFEST=compiler/selfhost/units.driver.manifest \
        ./scripts/build-selfhost.sh "$TMP/driver" > "$TMP/build.log" 2>&1; then
    echo "FAIL: integrated driver build"; cat "$TMP/build.log"; exit 1
fi

run_corpus() { # mode corpus outfile -> driver per-file, stdout into outfile
    mode="$1"; corpus="$2"; outf="$3"
    : > "$outf"
    while IFS= read -r f; do
        [ -n "$f" ] || continue
        "$TMP/driver" "$f" "--emit=$mode" >> "$outf" 2>> "$TMP/err"
    done < "$corpus"
}

# mode | corpus : run twice, cmp, count
check_mode() {
    mode="$1"; corpus="$2"
    run_corpus "$mode" "$corpus" "$TMP/1.out"
    run_corpus "$mode" "$corpus" "$TMP/2.out"
    checks=$((checks + 1))
    if ! cmp -s "$TMP/1.out" "$TMP/2.out"; then
        echo "FAIL: --emit=$mode is not deterministic"
        diff "$TMP/1.out" "$TMP/2.out" | head -10
        fail=1
    fi
}

check_mode ast tests/selfhost/parser_corpus.txt
check_mode sem tests/selfhost/semantic_corpus.txt
check_mode ir tests/selfhost/ir_corpus.txt
check_mode ir-verified tests/selfhost/ir_corpus.txt
check_mode optimized tests/selfhost/ir_corpus.txt
check_mode sir tests/selfhost/ir_corpus.txt

if [ "$fail" = 0 ]; then
    echo "selfhost pipeline: $checks checks passed (6 modes deterministic)"
fi
exit "$fail"
