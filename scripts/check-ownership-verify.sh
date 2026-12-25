#!/bin/sh
# SURU 0.14 shared ownership fixture agreement harness.
# Runs the C parity ownership verifier and the SURU-written ownership verifier
# on the same SIR 1 fixtures + side contract overlays; classes must match the
# shared expectation exactly.
set -eu
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"
TMP="$(mktemp -d /tmp/kilo/suru-ownership.XXXXXX)"
trap 'rm -rf "$TMP"' EXIT
SURU_BIN="${SURU_BIN:-$ROOT/build/compiler/suru}"
RUNTIME_ARCHIVE="${SURU_RUNTIME_ARCHIVE:-$ROOT/build/runtime/libsuru-runtime.a}"
OWNERSHIP_C="${OWNERSHIP_C:-$ROOT/build/tests/test_ownership}"

if ! SURU_BIN="$SURU_BIN" SURU_RUNTIME_ARCHIVE="$RUNTIME_ARCHIVE" \
        MANIFEST=compiler/selfhost/units.ownership.manifest \
        ./scripts/build-selfhost.sh "$TMP/ownership-driver" > "$TMP/build.log" 2>&1; then
    echo "FAIL: SURU ownership driver build"
    cat "$TMP/build.log"
    exit 1
fi

"$OWNERSHIP_C" > "$TMP/c_selftest.txt" 2> "$TMP/c_selftest.err" || {
    cat "$TMP/c_selftest.txt"
    cat "$TMP/c_selftest.err"
    exit 1
}

count=0
while IFS=' ' read -r fixture expected _rest; do
    case "$fixture" in ''|'#'*) continue ;; esac
    path="tests/ownership/$fixture"
    want="OWNERSHIP $path $expected"
    c_out=$("$OWNERSHIP_C" --fixture "$path")
    s_out=$("$TMP/ownership-driver" "$path" tests/ownership/contracts.txt)
    if [ "$c_out" != "$want" ]; then
        echo "FAIL C ownership fixture: $path"
        echo "  expected: $want"
        echo "  actual:   $c_out"
        exit 1
    fi
    if [ "$s_out" != "$want" ]; then
        echo "FAIL SURU ownership fixture: $path"
        echo "  expected: $want"
        echo "  actual:   $s_out"
        exit 1
    fi
    if [ "$c_out" != "$s_out" ]; then
        echo "FAIL C/SURU ownership class disagreement: $path"
        exit 1
    fi
    case "$expected" in
        ok)
            sv_out=$("$SURU_BIN" sir-verify "$path" 2>&1)
            if [ "$sv_out" != "OK" ]; then
                echo "FAIL C sir-verify rejected valid ownership fixture: $path: $sv_out"
                exit 1
            fi
            ;;
        *)
            base=$(basename "$fixture" .sir)
            if grep -q "^$base " tests/ownership/contracts.txt; then
                # Side contract metadata is compiler-internal; sir-verify has
                # no contract overlay. C/SURU class agreement above covers it.
                :
            else
                sv_out=$("$SURU_BIN" sir-verify "$path" 2>&1)
                case "$sv_out" in
                    *"ownership-$expected"*) ;;
                    *)
                        echo "FAIL C sir-verify class mismatch for $path: $sv_out"
                        exit 1
                        ;;
                esac
            fi
            ;;
    esac
    count=$((count + 1))
done < tests/ownership/ownership_expected.txt

echo "ownership_verify: $count fixtures, C and SURU agree"
