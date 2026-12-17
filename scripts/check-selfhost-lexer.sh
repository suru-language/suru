#!/bin/sh
# Differential self-hosted lexer harness: build the SURU lexer from its
# units and compare its canonical output against the C lexer on fixtures.
set -u
cd "$(dirname "$0")/.."
SURU="${SURU_BIN:-./build/compiler/suru}"
C_LEXER="${C_LEXER_BIN:-./build/tests/c_lexer_dump}"
TMP="$(mktemp -d /tmp/kilo/suru-selfhost-lexer.XXXXXX)"
trap 'rm -rf "$TMP"' EXIT
fail=0; checks=0

FIXTURES="examples/hello.suru tests/programs/valid/arithmetic.suru tests/programs/valid/conditional.suru tests/programs/valid/function.suru tests/programs/valid/expression.suru tests/programs/invalid/unterminated_text.suru tests/programs/invalid/unexpected_char.suru tests/selfhost/fixtures/invalid_unterminated_text.suru tests/selfhost/fixtures/invalid_unexpected_char.suru tests/selfhost/fixtures/invalid_escape.suru tests/selfhost/fixtures/valid_braces.suru tests/selfhost/fixtures/modules_use_share.suru"

cat compiler/selfhost/lexer/token_model.suru \
    compiler/selfhost/lexer/lexer.suru \
    compiler/selfhost/lexer/driver.suru > "$TMP/selfhost_lexer.suru"

if ! "$SURU" build "$TMP/selfhost_lexer.suru" -o "$TMP/selfhost_lexer" > "$TMP/build.log" 2>&1; then
    echo "FAIL: self-hosted lexer build"; cat "$TMP/build.log"; exit 1
fi

if ! "$TMP/selfhost_lexer" > "$TMP/suru.out" 2> "$TMP/suru.err"; then
    echo "FAIL: self-hosted lexer run"; cat "$TMP/suru.err"; exit 1
fi
checks=$((checks + 1))
if [ -s "$TMP/suru.err" ]; then
    echo "FAIL: self-hosted lexer emitted diagnostics:"
    cat "$TMP/suru.err"
    fail=1
fi

"$C_LEXER" $FIXTURES > "$TMP/c.out" 2>&1
checks=$((checks + 1))
if ! cmp -s "$TMP/c.out" "$TMP/suru.out"; then
    echo "FAIL: self-hosted lexer output differs from the C lexer"
    diff "$TMP/c.out" "$TMP/suru.out" | head -20
    fail=1
fi

if [ "$fail" = 0 ]; then
    echo "selfhost lexer: $checks checks passed"
fi
exit "$fail"
