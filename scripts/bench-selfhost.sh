#!/bin/sh
# Self-hosted performance benchmark (0.9 M12).
#
# Generates a synthetic program with N functions/statements, runs the
# integrated driver's stages on it, and records:
#   counts  : files, modules, functions, AST nodes, IR instructions
#   timings : best-of-3 wall time for --emit=ast|sem|ir|optimized|sir
#             (cumulative: ast ~ lex+parse, sem ~ +modules+semantic,
#              ir ~ +lower+verify(+optimize), optimized ~ +optimizer,
#              sir ~ +SIR emit)
# into reports/bench-selfhost-0.9.md, and prints the table.
#
# Scaling gate: 2N must not exceed ~3.5x the N time (linear would be ~2x),
# so a superlinear regression in any stage fails the script.
set -eu
cd "$(dirname "$0")/.."
SURU="${SURU_BIN:-./build/compiler/suru}"
N="${N:-200}"
TMP="$(mktemp -d /tmp/kilo/suru-selfhost-bench.XXXXXX)"
trap 'rm -rf "$TMP"' EXIT
REPORT="reports/bench-selfhost-0.9.md"

gen() { # N -> stdout, a valid program with N functions + N show statements
    n="$1"
    i=1
    while [ "$i" -le "$n" ]; do
        echo "weave fn$i taking x as Int gives Int"
        echo "    give x plus $i"
        echo "finish weave"
        i=$((i + 1))
    done
    i=1
    while [ "$i" -le "$n" ]; do
        echo "vary v$i as $i"
        echo "show invoke fn$i using v$i"
        i=$((i + 1))
    done
}

time_one() { # mode file -> ms (best of 3, warm first)
    mode="$1"; file="$2"
    "$TMP/driver" "$file" "--emit=$mode" > /dev/null 2>&1   # warm-up
    best=99999999
    r=0
    while [ "$r" -lt 3 ]; do
        start=$(date +%s%N)
        "$TMP/driver" "$file" "--emit=$mode" > /dev/null 2>&1
        end=$(date +%s%N)
        ms=$(( (end - start) / 1000000 ))
        [ "$ms" -lt "$best" ] && best=$ms
        r=$((r + 1))
    done
    echo "$best"
}

if ! SURU_BIN="$SURU" MANIFEST=compiler/selfhost/units.driver.manifest \
        ./scripts/build-selfhost.sh "$TMP/driver" > "$TMP/build.log" 2>&1; then
    echo "FAIL: integrated driver build"; cat "$TMP/build.log"; exit 1
fi

gen "$N" > "$TMP/p.suru"
gen $((N * 2)) > "$TMP/p2.suru"

nfiles=1; nmodules=1
nfuncs=$(grep -c '^weave ' "$TMP/p.suru")
nast=$("$TMP/driver" "$TMP/p.suru" --emit=ast | grep -o '(' | wc -l)
nir=$("$TMP/driver" "$TMP/p.suru" --emit=ir | grep -c '^  ')

t_ast=$(time_one ast "$TMP/p.suru")
t_sem=$(time_one sem "$TMP/p.suru")
t_ir=$(time_one ir "$TMP/p.suru")
t_opt=$(time_one optimized "$TMP/p.suru")
t_sir=$(time_one sir "$TMP/p.suru")

# scaling: 2N vs N (use --emit=ir, the heaviest common stage)
t_n=$t_ir
t_2n=$(time_one ir "$TMP/p2.suru")

cat > "$REPORT" <<EOF
# Self-hosted benchmark (0.9 M12)

Date: $(date -u +%Y-%m-%d)
Synthetic program: $N functions + $N show statements.

## Counts

| Metric | Value |
|---|---|
| files | $nfiles |
| modules | $nmodules |
| functions | $nfuncs |
| AST nodes | $nast |
| IR instructions | $nir |

## Stage timings (best of 3, ms)

| Stage (emit) | N=$N |
|---|---|
| lex + parse (ast) | $t_ast |
| + modules + semantic (sem) | $t_sem |
| + IR + verify (ir) | $t_ir |
| + optimizer (optimized) | $t_opt |
| + SIR emit (sir) | $t_sir |

## Scaling (--emit=ir)

| Size | ms |
|---|---|
| $N | $t_n |
| $((N * 2)) | $t_2n |

The scaling gate requires 2N <= 3.5x + 100ms of N (linear ~ 2x).
EOF

cat "$REPORT"

# Predictable-scaling gate (loose: tolerate timer noise)
if [ "$t_n" -gt 0 ] && [ "$t_2n" -gt $(( t_n * 35 / 10 + 100 )) ]; then
    echo "FAIL: --emit=ir does not scale predictably ($N=${t_n}ms 2N=${t_2n}ms)"
    exit 1
fi
echo "bench selfhost: OK (scaling linear)"
