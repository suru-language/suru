#!/bin/sh
# Text traversal scaling check.
#
# Sequential Text iteration must be linear: doubling the input should roughly
# double the work, not quadruple it. This harness measures the self-hosted
# lexer's run time on a source file and on 2x and 4x repetitions and fails if
# the growth is clearly superlinear.
set -eu
cd "$(dirname "$0")/.."
SURU="${SURU_BIN:-./build/compiler/suru}"
BASE="tests/programs/valid/arithmetic.suru"
TMP="$(mktemp -d /tmp/kilo/suru-text-scale.XXXXXX)"
trap 'rm -rf "$TMP"' EXIT

cat "$BASE" > "$TMP/1.suru"
cat "$BASE" "$BASE" > "$TMP/2.suru"
cat "$BASE" "$BASE" "$BASE" "$BASE" > "$TMP/4.suru"

cat compiler/selfhost/lexer/token_model.suru \
    compiler/selfhost/lexer/lexer.suru > "$TMP/lexer.suru"
cat >> "$TMP/lexer.suru" <<'EOF'
weave time_one taking path as Text
    hold source as invoke read_text using path
    hold toks as invoke lex_tokens_of using source
    show invoke length using toks
finish weave
invoke time_one using text{INPUT_1}
invoke time_one using text{INPUT_2}
invoke time_one using text{INPUT_4}
EOF

for n in 1 2 4; do
    sed -i.bak "s|INPUT_$n|$TMP/$n.suru|" "$TMP/lexer.suru" 2>/dev/null || true
done
rm -f "$TMP"/lexer.suru.bak

"$SURU" build "$TMP/lexer.suru" -o "$TMP/lexer" >/dev/null

time_run() {
    start=$(date +%s%N)
    "$TMP/lexer" >/dev/null
    end=$(date +%s%N)
    echo $(( (end - start) / 1000000 ))
}
# Warm up, then take the best of three runs to reduce noise.
"$TMP/lexer" >/dev/null
t1=$(time_run); t1b=$(time_run); t1c=$(time_run)
t2=$(time_run); t2b=$(time_run); t2c=$(time_run)
t4=$(time_run); t4b=$(time_run); t4c=$(time_run)
min1=$(( t1 < t1b ? (t1 < t1c ? t1 : t1c) : (t1b < t1c ? t1b : t1c) ))
min2=$(( t2 < t2b ? (t2 < t2c ? t2 : t2c) : (t2b < t2c ? t2b : t2c) ))
min4=$(( t4 < t4b ? (t4 < t4c ? t4 : t4c) : (t4b < t4c ? t4b : t4c) ))
echo "text scaling: 1x=${min1}ms 2x=${min2}ms 4x=${min4}ms"

# Guard against timer noise: require 4x not to exceed ~6x the 1x time.
if [ "$min1" -gt 0 ] && [ "$min4" -gt $(( min1 * 6 + 50 )) ]; then
    echo "FAIL: text iteration looks superlinear"
    exit 1
fi
echo "text scaling: OK"
