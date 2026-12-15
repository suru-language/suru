#!/bin/sh
# Differential self-hosted parser harness: build the SURU frontend from the
# unit manifest and compare its canonical AST records against the C parser.
set -u
cd "$(dirname "$0")/.."
SURU="${SURU_BIN:-./build/compiler/suru}"
C_PARSER="${C_PARSER_BIN:-./build/tests/c_parser_dump}"
TMP="$(mktemp -d /tmp/kilo/suru-selfhost-parser.XXXXXX)"
trap 'rm -rf "$TMP"' EXIT
fail=0; checks=0

FIXTURES="examples/hello.suru examples/arithmetic.suru examples/functions.suru tests/programs/valid/arithmetic.suru tests/programs/valid/conditional.suru tests/programs/valid/function.suru tests/programs/valid/expression.suru tests/programs/invalid/unterminated_text.suru"

if ! "$SURU_BIN" >/dev/null 2>&1; then :; fi
if ! SURU_BIN="$SURU" MANIFEST=compiler/selfhost/units.parser.manifest \
        ./scripts/build-selfhost.sh "$TMP/frontend" > "$TMP/build.log" 2>&1; then
    echo "FAIL: self-hosted frontend build"; cat "$TMP/build.log"; exit 1
fi

if ! "$TMP/frontend" > "$TMP/suru.out" 2> "$TMP/suru.err"; then
    echo "FAIL: self-hosted frontend run"; cat "$TMP/suru.err"; exit 1
fi
checks=$((checks + 1))
if [ -s "$TMP/suru.err" ]; then
    echo "FAIL: self-hosted frontend diagnostics:"
    cat "$TMP/suru.err"
    fail=1
fi

"$C_PARSER" $FIXTURES > "$TMP/c.out" 2>&1
checks=$((checks + 1))
if ! cmp -s "$TMP/c.out" "$TMP/suru.out"; then
    echo "FAIL: self-hosted parser output differs from the C parser"
    diff "$TMP/c.out" "$TMP/suru.out" | head -20
    fail=1
fi

if [ "$fail" = 0 ]; then
    echo "selfhost parser: $checks checks passed"
fi
exit "$fail"
