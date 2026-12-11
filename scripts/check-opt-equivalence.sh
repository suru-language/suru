#!/bin/sh
# -O0/-O1 equivalence harness: every valid fixture must produce identical
# stdout and exit status at both optimization levels.
set -e
cd "$(dirname "$0")/.."
SURU="${SURU_BIN:-./build/compiler/suru}"
TMP="$(mktemp -d /tmp/kilo/suru-o-eq.XXXXXX)"
trap 'rm -rf "$TMP"' EXIT

fail=0
for f in examples/*.suru tests/programs/valid/*.suru; do
    base="$(basename "$f" .suru)"
    if ! "$SURU" build "$f" -O0 -o "$TMP/$base.o0" >/dev/null 2>&1; then
        echo "EQUIV FAIL: -O0 build failed: $f"
        fail=1
        continue
    fi
    if ! "$SURU" build "$f" -O1 -o "$TMP/$base.o1" >/dev/null 2>&1; then
        echo "EQUIV FAIL: -O1 build failed: $f"
        fail=1
        continue
    fi
    "$TMP/$base.o0" > "$TMP/$base.out0" 2>&1; rc0=$?
    "$TMP/$base.o1" > "$TMP/$base.out1" 2>&1; rc1=$?
    if [ "$rc0" != "$rc1" ]; then
        echo "EQUIV FAIL: exit status differs for $f ($rc0 vs $rc1)"
        fail=1
        continue
    fi
    if ! diff -q "$TMP/$base.out0" "$TMP/$base.out1" >/dev/null; then
        echo "EQUIV FAIL: output differs for $f"
        diff "$TMP/$base.out0" "$TMP/$base.out1" | head -5
        fail=1
    fi
done

if [ "$fail" = 0 ]; then
    echo "all fixtures: -O0 and -O1 equivalent"
fi
exit "$fail"
