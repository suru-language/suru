#!/bin/sh
# Self-hosted SIR 1 interchange harness (0.9 M7).
#
# Builds the SURU SIR units into a frontend and proves the SIR interchange
# contract on the shared corpus (tests/selfhost/ir_corpus.txt):
#   1. SURU round-trip: lower -> write SIR -> read back -> re-render, and
#      require the re-rendered canonical IR to equal the original render for
#      every corpus program (54/54 `SIR ... ok` lines).
#   2. C-read equivalence: for every corpus program, emit SIR with the SURU
#      writer, read it with the C reader (`suru sir-dump`), and require the
#      dump to equal `suru ir <file>` byte-for-byte.
#   3. Emit determinism: emitting the same program twice is byte-identical.
#   4. Malformed rejection: every tests/selfhost/sir_invalid/*.sir fixture
#      must be rejected by the C reader (`suru sir-verify` prints ERR) and by
#      the SURU reader (`sir_frontend --read` prints ERR).
set -u
cd "$(dirname "$0")/.."
SURU="${SURU_BIN:-./build/compiler/suru}"
TMP="$(mktemp -d /tmp/kilo/suru-selfhost-sir.XXXXXX)"
trap 'rm -rf "$TMP"' EXIT
fail=0; checks=0
n_corpus=54
n_invalid=15

if ! SURU_BIN="$SURU" MANIFEST=compiler/selfhost/units.sir.manifest \
        ./scripts/build-selfhost.sh "$TMP/frontend" > "$TMP/build.log" 2>&1; then
    echo "FAIL: self-hosted SIR frontend build"; cat "$TMP/build.log"; exit 1
fi

# --- 1. SURU round-trip over the corpus ---------------------------------
if ! "$TMP/frontend" > "$TMP/suru.out" 2> "$TMP/suru.err"; then
    echo "FAIL: self-hosted SIR frontend run"; cat "$TMP/suru.err"; exit 1
fi
checks=$((checks + 1))
if [ -s "$TMP/suru.err" ]; then
    echo "FAIL: self-hosted SIR frontend diagnostics:"; cat "$TMP/suru.err"; fail=1
fi

n_ok="$(grep -c ' ok$' "$TMP/suru.out" 2>/dev/null || true)"
checks=$((checks + 1))
if [ "$n_ok" != "$n_corpus" ]; then
    echo "FAIL: expected $n_corpus round-trip ok (got $n_ok)"
    grep -v ' ok$' "$TMP/suru.out" | head -20
    fail=1
fi

# --- 2. C-read equivalence + 3. emit determinism over the corpus ---------
c=0
while IFS= read -r f; do
    [ -n "$f" ] || continue
    c=$((c + 1))
    "$TMP/frontend" --emit --real "$f" > "$TMP/$c.sir" 2> "$TMP/e.err"
    if [ -s "$TMP/e.err" ]; then
        echo "FAIL: emit $f: $(cat "$TMP/e.err")"; fail=1; continue
    fi
    "$SURU" sir-dump "$TMP/$c.sir" > "$TMP/$c.dump" 2> "$TMP/d.err"
    if [ -s "$TMP/d.err" ]; then
        echo "FAIL: sir-dump $f: $(cat "$TMP/d.err")"; fail=1; continue
    fi
    "$SURU" ir "$f" > "$TMP/$c.ir" 2> "$TMP/i.err"
    if ! cmp -s "$TMP/$c.dump" "$TMP/$c.ir"; then
        echo "FAIL: C-read dump differs from suru ir for $f"
        diff "$TMP/$c.dump" "$TMP/$c.ir" | head -10
        fail=1
    fi
    # determinism: re-emit and require byte-identical SIR text
    "$TMP/frontend" --emit --real "$f" > "$TMP/${c}b.sir" 2>/dev/null
    if ! cmp -s "$TMP/$c.sir" "$TMP/${c}b.sir"; then
        echo "FAIL: SIR emit is not deterministic for $f"; fail=1
    fi
done < tests/selfhost/ir_corpus.txt
checks=$((checks + 1))
if [ "$c" != "$n_corpus" ]; then
    echo "FAIL: expected $n_corpus corpus programs (got $c)"; fail=1
fi

# --- 4. malformed fixtures rejected by both readers ----------------------
n_rej_c=0; n_rej_s=0
for fx in tests/selfhost/sir_invalid/*.sir; do
    if "$SURU" sir-verify "$fx" 2>/dev/null | grep -q '^ERR'; then
        n_rej_c=$((n_rej_c + 1))
    else
        echo "FAIL: C reader accepted $fx"; fail=1
    fi
    if "$TMP/frontend" --read "$fx" 2>/dev/null | grep -q '^ERR'; then
        n_rej_s=$((n_rej_s + 1))
    else
        echo "FAIL: SURU reader accepted $fx"; fail=1
    fi
done
checks=$((checks + 1))
if [ "$n_rej_c" != "$n_invalid" ] || [ "$n_rej_s" != "$n_invalid" ]; then
    echo "FAIL: expected $n_invalid fixtures rejected (C=$n_rej_c SURU=$n_rej_s)"
    fail=1
fi

if [ "$fail" = 0 ]; then
    echo "selfhost sir: $checks checks passed ($n_ok roundtrip, $c equivalence, $n_invalid rejected)"
fi
exit "$fail"
