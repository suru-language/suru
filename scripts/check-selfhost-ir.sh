#!/bin/sh
# Differential self-hosted IR harness: build the SURU IR prototype from its
# units and compare its dumped IR against `suru ir` for the corpus.
set -u
cd "$(dirname "$0")/.."
SURU="${SURU_BIN:-./build/compiler/suru}"
TMP="$(mktemp -d /tmp/kilo/suru-selfhost-ir.XXXXXX)"
trap 'rm -rf "$TMP"' EXIT
fail=0; checks=0

if ! SURU_BIN="$SURU" MANIFEST=compiler/selfhost/units.ir.manifest \
        ./scripts/build-selfhost.sh "$TMP/frontend" > "$TMP/build.log" 2>&1; then
    echo "FAIL: self-hosted IR frontend build"; cat "$TMP/build.log"; exit 1
fi

if ! "$TMP/frontend" > "$TMP/suru.out" 2> "$TMP/suru.err"; then
    echo "FAIL: self-hosted IR frontend run"; cat "$TMP/suru.err"; exit 1
fi
checks=$((checks + 1))
if [ -s "$TMP/suru.err" ]; then
    echo "FAIL: self-hosted IR frontend diagnostics:"
    cat "$TMP/suru.err"
    fail=1
fi

: > "$TMP/c.out"
while IFS= read -r fixture; do
    [ -z "$fixture" ] && continue
    "$SURU" ir "$fixture" >> "$TMP/c.out" 2>&1
done < tests/selfhost/ir_corpus.txt
checks=$((checks + 1))
if ! cmp -s "$TMP/c.out" "$TMP/suru.out"; then
    echo "FAIL: self-hosted IR output differs from the C compiler"
    diff "$TMP/c.out" "$TMP/suru.out" | head -40
    fail=1
fi

if [ "$fail" = 0 ]; then
    echo "selfhost IR: $checks checks passed"
fi
exit "$fail"
