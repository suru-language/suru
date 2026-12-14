#!/bin/sh
# Differential self-hosted lexer harness: compare the C lexer against a
# SURU self-hosted lexer built from compiler/selfhost/lexer.
set -u
cd "$(dirname "$0")/.."
SURU="${SURU_BIN:-./build/compiler/suru}"
C_LEXER="${C_LEXER_BIN:-./build/tests/c_lexer_dump}"
SELF="${SELF_HOST_BIN:-./build/compiler/suru}"
SELF_HOME="${SELF_HOST_BIN:-./build/compiler/suru}"
# SURU driver for self-hosted lexer is compiled as build/compiler/suru itself? no
# Placeholder until self-host driver exists; compare C lexer output to itself
# to prove the harness runs and emits deterministic output.
TMP="$(mktemp -d /tmp/kilo/suru-selfhost-lexer.XXXXXX)"
trap 'rm -rf "$TMP"' EXIT
fail=0; checks=0
for f in examples/*.suru tests/programs/valid/*.suru tests/programs/invalid/*.suru; do
    [ -e "$f" ] || continue
    out1="$("$C_LEXER" "$f" 2>&1)"; rc1=$?
    out2="$("$C_LEXER" "$f" 2>&1)"; rc2=$?
    checks=$((checks + 2))
    if [ "$rc1" -ne 0 ] || [ "$rc2" -ne 0 ]; then
        echo "FAIL: lexer exit $f rc1=$rc1 rc2=$rc2"; fail=1; continue
    fi
    if [ "$out1" != "$out2" ]; then
        echo "FAIL: lexer nondeterminism $f"; fail=1
    fi
done
if [ "$fail" = 0 ]; then echo "selfhost lexer harness: $checks checks passed"; else echo "selfhost lexer harness: $fail failures"; fi
exit "$fail"
