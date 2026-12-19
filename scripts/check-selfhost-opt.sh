#!/bin/sh
# Self-hosted optimizer harness (0.9 M6).
#
# Builds the SURU optimizer from its units, runs it over the IR corpus, and
# requires the optimized IR dump to be byte-identical to
# `suru ir --optimized` for every corpus program. A second run must be
# reproducible, and the output must match tests/selfhost/optimizer_expected.txt.
set -u
cd "$(dirname "$0")/.."
SURU="${SURU_BIN:-./build/compiler/suru}"
TMP="$(mktemp -d /tmp/kilo/suru-selfhost-opt.XXXXXX)"
trap 'rm -rf "$TMP"' EXIT
fail=0; checks=0

if ! SURU_BIN="$SURU" MANIFEST=compiler/selfhost/units.optimizer.manifest \
        ./scripts/build-selfhost.sh "$TMP/optimizer" > "$TMP/build.log" 2>&1; then
    echo "FAIL: self-hosted optimizer build"; cat "$TMP/build.log"; exit 1
fi

if ! "$TMP/optimizer" -O1 > "$TMP/suru.out" 2> "$TMP/suru.err"; then
    echo "FAIL: self-hosted optimizer run"; cat "$TMP/suru.err"; exit 1
fi
checks=$((checks + 1))
if [ -s "$TMP/suru.err" ]; then
    echo "FAIL: self-hosted optimizer diagnostics:"; cat "$TMP/suru.err"; fail=1
fi

: > "$TMP/c.out"
while IFS= read -r f; do
    [ -n "$f" ] || continue
    "$SURU" ir "$f" --optimized >> "$TMP/c.out" 2>&1
done < tests/selfhost/ir_corpus.txt

checks=$((checks + 1))
if ! cmp -s "$TMP/c.out" "$TMP/suru.out"; then
    echo "FAIL: optimized IR differs from the C compiler"
    diff "$TMP/c.out" "$TMP/suru.out" | head -40
    fail=1
fi

checks=$((checks + 1))
if ! cmp -s tests/selfhost/optimizer_expected.txt "$TMP/suru.out"; then
    echo "FAIL: optimized IR differs from tests/selfhost/optimizer_expected.txt"
    diff tests/selfhost/optimizer_expected.txt "$TMP/suru.out" | head -40
    fail=1
fi

"$TMP/optimizer" -O1 > "$TMP/suru2.out" 2>/dev/null
checks=$((checks + 1))
if ! cmp -s "$TMP/suru.out" "$TMP/suru2.out"; then
    echo "FAIL: optimized IR output is not deterministic"; fail=1
fi

: > "$TMP/plain.out"
while IFS= read -r f; do
    [ -n "$f" ] || continue
    "$SURU" ir "$f" >> "$TMP/plain.out" 2>&1
done < tests/selfhost/ir_corpus.txt

checks=$((checks + 1))
if ! "$TMP/optimizer" -O0 > "$TMP/o0.out" 2>/dev/null; then
    echo "FAIL: self-hosted optimizer -O0 run"; fail=1
fi

checks=$((checks + 1))
if ! cmp -s "$TMP/plain.out" "$TMP/o0.out"; then
    echo "FAIL: -O0 must reproduce the unoptimized IR dump"
    diff "$TMP/plain.out" "$TMP/o0.out" | head -20
    fail=1
fi

if [ "$fail" = 0 ]; then
    echo "selfhost optimizer: $checks checks passed"
fi
exit "$fail"
