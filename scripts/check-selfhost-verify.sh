#!/bin/sh
# Self-hosted IR verifier harness: build the SURU verifier from its units,
# verify the lowered IR of every corpus program, and run the in-memory
# malformed fixtures. The output must match tests/selfhost/verify_expected.txt
# exactly (one VERIFY line per corpus program, one FIXTURE line per fixture).
set -u
cd "$(dirname "$0")/.."
SURU="${SURU_BIN:-./build/compiler/suru}"
TMP="$(mktemp -d /tmp/kilo/suru-selfhost-verify.XXXXXX)"
trap 'rm -rf "$TMP"' EXIT
fail=0; checks=0

if ! SURU_BIN="$SURU" MANIFEST=compiler/selfhost/units.verify.manifest \
        ./scripts/build-selfhost.sh "$TMP/verifier" > "$TMP/build.log" 2>&1; then
    echo "FAIL: self-hosted verifier build"; cat "$TMP/build.log"; exit 1
fi

if ! "$TMP/verifier" > "$TMP/suru.out" 2> "$TMP/suru.err"; then
    echo "FAIL: self-hosted verifier run"; cat "$TMP/suru.err"; exit 1
fi
checks=$((checks + 1))
if [ -s "$TMP/suru.err" ]; then
    echo "FAIL: self-hosted verifier diagnostics:"
    cat "$TMP/suru.err"
    fail=1
fi

checks=$((checks + 1))
if ! cmp -s tests/selfhost/verify_expected.txt "$TMP/suru.out"; then
    echo "FAIL: self-hosted verifier output differs from the expectations"
    diff tests/selfhost/verify_expected.txt "$TMP/suru.out" | head -40
    fail=1
fi

n_ok="$(grep -c '^VERIFY .* ok$' "$TMP/suru.out" 2>/dev/null || true)"
n_fixture="$(grep -c '^FIXTURE ' "$TMP/suru.out" 2>/dev/null || true)"
checks=$((checks + 1))
if [ "$n_ok" != "54" ] || [ "$n_fixture" != "12" ]; then
    echo "FAIL: expected 54 verified programs and 12 fixtures (got $n_ok/$n_fixture)"
    fail=1
fi

if [ "$fail" = 0 ]; then
    echo "selfhost verify: $checks checks passed ($n_ok programs, $n_fixture fixtures)"
fi
exit "$fail"
