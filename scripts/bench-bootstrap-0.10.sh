#!/bin/sh
# SURU 0.10.0 bootstrap performance benchmark.
#
# Times the individual bootstrap stages (combined source build, SIR emit,
# SIR verify, SIR -> executable via sir-build) on the canonical compiler
# source and records counts + best-of-3 timings into
# reports/bench-bootstrap-0.10.md, then prints the table.
#
# A superlinear regression guard compares the full B0 pipeline against a
# reduced source (first half of the manifest); the full run must stay under
# ~2.5x the half run + 500ms.
set -eu
cd "$(dirname "$0")/.."
SURU="${SURU_BIN:-./build/compiler/suru}"
MANIFEST="${MANIFEST:-compiler/selfhost/units.driver.manifest}"
TMP="$(mktemp -d /tmp/kilo/suru-bench-bootstrap.XXXXXX)"
trap 'rm -rf "$TMP"' EXIT
REPORT="reports/bench-bootstrap-0.10.md"

# ---- build combined sources: full + reduced (first half of the manifest) --
make_combined() { # manifest out
    : > "$2"
    while IFS= read -r unit || [ -n "$unit" ]; do
        case "$unit" in ''|'#'*) continue ;; esac
        cat "$unit" >> "$2"
        printf '\n' >> "$2"
    done < "$1"
}
make_combined "$MANIFEST" "$TMP/full.suru"
nunits_all=$(grep -vc '^#' "$MANIFEST" | awk '{print $1-0}')
head -n $((nunits_all / 2)) "$MANIFEST" | grep -v '^#' > "$TMP/half.manifest"
make_combined "$TMP/half.manifest" "$TMP/half.suru"

step_time() { # label cmd... -> prints "label = N ms" to a timing file
    label="$1"; shift
    best=999999999
    r=0
    while [ "$r" -lt 3 ]; do
        start=$(date +%s%N)
        "$@" > /dev/null 2>&1
        end=$(date +%s%N)
        ms=$(( (end - start) / 1000000 ))
        [ "$ms" -lt "$best" ] && best=$ms
        r=$((r + 1))
    done
    echo "$best"
}

# ---- counts ---------------------------------------------------------------
nunits=$(grep -vc '^#' "$MANIFEST" | awk '{print $1-0}')
nlines=$(wc -l < "$TMP/full.suru")
b0_seed="$TMP/b0-seed"
"$SURU" build "$TMP/full.suru" -o "$b0_seed" > /dev/null 2>&1
t_b0build=$(step_time "B0 seed build" "$SURU" build "$TMP/full.suru" -o "$b0_seed")
"$b0_seed" "$TMP/full.suru" --emit=sir -O0 > "$TMP/full.sir" 2>/dev/null
t_b0emit=$(step_time "B0 SIR emit" "$b0_seed" "$TMP/full.suru" --emit=sir -O0)
t_b0opt=$(step_time "B0 optimized emit" "$b0_seed" "$TMP/full.suru" --emit=optimized -O1)
t_b1build=$(step_time "B1 sir-build" "$SURU" sir-build "$TMP/full.sir" -o "$TMP/b1" -O0)

# reduced run for the scaling gate
t_half_b0emit=$(step_time "half B0 SIR emit" "$b0_seed" "$TMP/half.suru" --emit=sir -O0)

cat > "$REPORT" <<EOF
# Bootstrap benchmark (0.10 M5)

Date: $(date -u +%Y-%m-%d)
Input: canonical compiler source (units.driver.manifest).

## Counts

| Metric | Value |
|---|---|
| source units | $nunits |
| combined source lines | $nlines |

## Stage timings (best of 3, ms)

| Stage | ms |
|---|---|
| B0 seed build (suru build) | $t_b0build |
| B0 SIR emit (--emit=sir -O0) | $t_b0emit |
| B0 optimized emit (--emit=optimized -O1) | $t_b0opt |
| B1 SIR -> executable (sir-build) | $t_b1build |
| half-source B0 SIR emit | $t_half_b0emit |

## Scaling guard (full vs half source, --emit=sir)

The gate requires full <= 2.5x half + 500ms (linear would be ~2x).
EOF

cat "$REPORT"

if [ "$t_half_b0emit" -gt 0 ] && [ "$t_b0emit" -gt $(( t_half_b0emit * 25 / 10 + 500 )) ]; then
    echo "FAIL: B0 SIR emit does not scale predictably (half=${t_half_b0emit}ms full=${t_b0emit}ms)" >&2
    exit 1
fi
echo "bench bootstrap: OK (scaling linear)"
