#!/bin/sh
# Self-hosted native gate (0.9 M8).
#
# For every corpus program, compile through the SURU front end -> SIR 1 ->
# `suru sir-build` (C reader -> verifier -> optimizer -> verifier -> backend)
# and run the produced binary. Compare stdout, stderr, and exit code against
# the reference binary built the ordinary way (`suru build`). No C front end
# (lexer/parser/semantic/IR builder) is involved on the SIR path.
#
# SIR 1 deliberately carries no source line numbers, so runtime diagnostics
# from SIR-built programs report line 0; the comparison normalizes the
# `path:NNN:` location prefix on stderr before diffing. This is the documented
# line-number deviation (docs/ir/sir-interchange-1.md).
set -u
cd "$(dirname "$0")/.."
SURU="${SURU_BIN:-./build/compiler/suru}"
TMP="$(mktemp -d /tmp/kilo/suru-selfhost-native.XXXXXX)"
trap 'rm -rf "$TMP"' EXIT
fail=0; checks=0
n_corpus=54

if ! SURU_BIN="$SURU" MANIFEST=compiler/selfhost/units.sir.manifest \
        ./scripts/build-selfhost.sh "$TMP/frontend" > "$TMP/build.log" 2>&1; then
    echo "FAIL: self-hosted SIR frontend build"; cat "$TMP/build.log"; exit 1
fi

norm() { sed -E 's/:[0-9][0-9]*:/:LINE:/' "$1"; }

n=0; npass=0
while IFS= read -r f; do
    [ -n "$f" ] || continue
    n=$((n + 1))
    for lvl in 0 1; do
        "$SURU" build "$f" -o "$TMP/ref" "-O$lvl" > /dev/null 2> "$TMP/refb.err"
        rbc=$?
        if [ "$rbc" -ne 0 ]; then
            echo "FAIL: reference build -O$lvl $f: $(head -1 "$TMP/refb.err")"
            fail=1; continue
        fi
        (cd "$TMP" && ./ref > ref.out 2> ref.err)
        rr=$?
        "$TMP/frontend" --emit --real "$f" > "$TMP/p.sir" 2> "$TMP/e.err"
        if [ -s "$TMP/e.err" ]; then
            echo "FAIL: emit $f: $(cat "$TMP/e.err")"; fail=1; continue
        fi
        "$SURU" sir-build "$TMP/p.sir" -o "$TMP/sir" "-O$lvl" > /dev/null 2> "$TMP/sirb.err"
        sbc=$?
        if [ "$sbc" -ne 0 ]; then
            echo "FAIL: sir-build -O$lvl $f: $(head -1 "$TMP/sirb.err")"
            fail=1; continue
        fi
        (cd "$TMP" && ./sir > sir.out 2> sir.err)
        sr=$?
        norm "$TMP/ref.err" > "$TMP/ref.err.n"
        norm "$TMP/sir.err" > "$TMP/sir.err.n"
        if ! cmp -s "$TMP/ref.out" "$TMP/sir.out" ||
           ! cmp -s "$TMP/ref.err.n" "$TMP/sir.err.n" ||
           [ "$rr" -ne "$sr" ]; then
            echo "FAIL: -O$lvl $f (ref_exit=$rr sir_exit=$sr)"
            echo "  stdout:"; diff "$TMP/ref.out" "$TMP/sir.out" | head -5
            echo "  stderr:"; diff "$TMP/ref.err.n" "$TMP/sir.err.n" | head -5
            fail=1
        else
            npass=$((npass + 1))
        fi
    done
done < tests/selfhost/ir_corpus.txt
checks=$((checks + 1))
if [ "$n" != "$n_corpus" ]; then
    echo "FAIL: expected $n_corpus corpus programs (got $n)"; fail=1
fi

if [ "$fail" = 0 ]; then
    echo "selfhost native: $checks checks passed ($n_corpus programs, $((n_corpus * 2)) builds, $npass equivalent)"
fi
exit "$fail"
