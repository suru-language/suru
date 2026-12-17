#!/bin/sh
# Differential self-hosted semantic harness: build the SURU frontend from the
# unit manifest and compare its canonical semantic records against the C analyzer.
set -u
cd "$(dirname "$0")/.."
SURU="${SURU_BIN:-./build/compiler/suru}"
C_SEMANTIC="${C_SEMANTIC_BIN:-./build/tests/c_semantic_dump}"
TMP="$(mktemp -d /tmp/kilo/suru-selfhost-semantic.XXXXXX)"
trap 'rm -rf "$TMP"' EXIT
fail=0; checks=0

FIXTURES="$(grep -v '^[[:space:]]*$' tests/selfhost/semantic_corpus.txt | tr '\n' ' ')"

if ! SURU_BIN="$SURU" MANIFEST=compiler/selfhost/units.semantic.manifest \
        ./scripts/build-selfhost.sh "$TMP/frontend" > "$TMP/build.log" 2>&1; then
    echo "FAIL: self-hosted semantic frontend build"; cat "$TMP/build.log"; exit 1
fi

if ! "$TMP/frontend" > "$TMP/suru.out" 2> "$TMP/suru.err"; then
    echo "FAIL: self-hosted semantic frontend run"; cat "$TMP/suru.err"; exit 1
fi
checks=$((checks + 1))
if [ -s "$TMP/suru.err" ]; then
    echo "FAIL: self-hosted semantic frontend diagnostics:"
    cat "$TMP/suru.err"
    fail=1
fi

"$C_SEMANTIC" $FIXTURES > "$TMP/c.out" 2>/dev/null
checks=$((checks + 1))
if ! cmp -s "$TMP/c.out" "$TMP/suru.out"; then
    echo "FAIL: self-hosted semantic output differs from the C analyzer"
    diff "$TMP/c.out" "$TMP/suru.out" | head -40
    fail=1
fi

if [ "$fail" = 0 ]; then
    echo "selfhost semantic: $checks checks passed"
fi
exit "$fail"