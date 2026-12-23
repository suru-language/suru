#!/bin/sh
# -O0/-O1 equivalence harness: every fixture must produce identical
# stdout, stderr, and exit status at both optimization levels.
# Includes programs with defined runtime errors (nonzero exit).
set -e
cd "$(dirname "$0")/.."
SURU="${SURU_BIN:-./build/compiler/suru}"
SURU_RUNTIME_ARCHIVE="${SURU_RUNTIME_ARCHIVE:-$PWD/build/runtime/libsuru-runtime.a}"
export SURU_RUNTIME_ARCHIVE
TMP="$(mktemp -d /tmp/kilo/suru-o-eq.XXXXXX)"
trap 'rm -rf "$TMP"' EXIT

fail=0
fixtures=""
for f in examples/*.suru tests/programs/valid/*.suru tests/programs/runtime/*.suru; do
    [ -f "$f" ] && fixtures="$fixtures $f"
done

for f in $fixtures; do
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
    if "$TMP/$base.o0" > "$TMP/$base.out0" 2> "$TMP/$base.err0"; then rc0=0; else rc0=$?; fi
    if "$TMP/$base.o1" > "$TMP/$base.out1" 2> "$TMP/$base.err1"; then rc1=0; else rc1=$?; fi
    if [ "$rc0" != "$rc1" ]; then
        echo "EQUIV FAIL: exit status differs for $f ($rc0 vs $rc1)"
        fail=1
        continue
    fi
    if ! diff -q "$TMP/$base.out0" "$TMP/$base.out1" >/dev/null; then
        echo "EQUIV FAIL: stdout differs for $f"
        diff "$TMP/$base.out0" "$TMP/$base.out1" | head -5
        fail=1
    fi
    if ! diff -q "$TMP/$base.err0" "$TMP/$base.err1" >/dev/null; then
        echo "EQUIV FAIL: stderr differs for $f"
        diff "$TMP/$base.err0" "$TMP/$base.err1" | head -5
        fail=1
    fi
done

if [ "$fail" = 0 ]; then
    echo "all fixtures: -O0 and -O1 equivalent (stdout, stderr, exit status)"
fi
exit "$fail"
