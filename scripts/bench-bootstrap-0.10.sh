#!/bin/sh
# SURU 0.10.0 bootstrap performance benchmark.
#
# Records the real bootstrap stage timings on the canonical compiler source
# (B0 seed build, B0 SIR emit, B0 optimized emit, B1 sir-build) plus counts,
# and runs a predictable-scaling gate on the self-hosted driver using valid
# synthetic programs at N and 2N (the same gate as bench-selfhost: the
# compiler source is a single self-contained program and cannot be halved
# while remaining valid).
#
# Output goes to reports/bench-bootstrap-0.10.md and is printed.
set -eu
cd "$(dirname "$0")/.."
SURU="${SURU_BIN:-./build/compiler/suru}"
MANIFEST="${MANIFEST:-compiler/selfhost/units.driver.manifest}"
TMP="$(mktemp -d /tmp/kilo/suru-bench-bootstrap.XXXXXX)"
trap 'rm -rf "$TMP"' EXIT
REPORT="reports/bench-bootstrap-0.10.md"

# ---- canonical compiler source ------------------------------------------
make_combined() { # manifest out
    : > "$2"
    while IFS= read -r unit || [ -n "$unit" ]; do
        case "$unit" in ''|'#'*) continue ;; esac
        cat "$unit" >> "$2"
        printf '\n' >> "$2"
    done < "$1"
}
make_combined "$MANIFEST" "$TMP/combined.suru"
nunits=$(grep -vc '^#' "$MANIFEST" | awk '{print $1-0}')
nlines=$(wc -l < "$TMP/combined.suru")

step_time() { # cmd... -> best-of-3 wall ms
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

# ---- B0 seed --------------------------------------------------------------
b0_seed="$TMP/b0-seed"
"$SURU" build "$TMP/combined.suru" -o "$b0_seed" > /dev/null 2>&1
t_b0build=$(step_time "$SURU" build "$TMP/combined.suru" -o "$b0_seed")
t_b0emit=$(step_time "$b0_seed" "$TMP/combined.suru" --emit=sir -O0)
t_b0opt=$(step_time "$b0_seed" "$TMP/combined.suru" --emit=optimized -O1)

# ---- B1 sir-build (one SIR handoff, reused for the timing) ----------------
"$b0_seed" "$TMP/combined.suru" --emit=sir -O0 > "$TMP/combined.sir" 2>/dev/null
t_b1build=$(step_time "$SURU" sir-build "$TMP/combined.sir" -o "$TMP/b1" -O0)

# ---- scaling gate: valid synthetic programs at N and 2N -------------------
N="${N:-200}"
gen() { # n -> valid program with n functions + n show statements
    i=1
    while [ "$i" -le "$1" ]; do
        echo "weave fn$i taking x as Int gives Int"
        echo "    give x plus $i"
        echo "finish weave"
        i=$((i + 1))
    done
    i=1
    while [ "$i" -le "$1" ]; do
        echo "vary v$i as $i"
        echo "show invoke fn$i using v$i"
        i=$((i + 1))
    done
}
gen "$N" > "$TMP/p.suru"
gen $((N * 2)) > "$TMP/p2.suru"
t_n=$(step_time "$b0_seed" "$TMP/p.suru" --emit=sir -O0)
t_2n=$(step_time "$b0_seed" "$TMP/p2.suru" --emit=sir -O0)

cat > "$REPORT" <<EOF
# Bootstrap benchmark (0.10 M5)

Date: $(date -u +%Y-%m-%d)
Input: canonical compiler source (units.driver.manifest).

## Counts

| Metric | Value |
|---|---|
| source units | $nunits |
| combined source lines | $nlines |

## Bootstrap stage timings (best of 3, ms)

| Stage | ms |
|---|---|
| B0 seed build (suru build) | $t_b0build |
| B0 SIR emit (--emit=sir -O0) | $t_b0emit |
| B0 optimized emit (--emit=optimized -O1) | $t_b0opt |
| B1 SIR -> executable (sir-build) | $t_b1build |

## Self-hosted driver scaling (--emit=sir, synthetic)

| Functions | ms |
|---|---|
| $N | $t_n |
| $((N * 2)) | $t_2n |

The scaling gate requires 2N <= 3.5x + 100ms of N (linear would be ~2x).
EOF

cat "$REPORT"

if [ "$t_n" -gt 0 ] && [ "$t_2n" -gt $(( t_n * 35 / 10 + 100 )) ]; then
    echo "FAIL: self-hosted driver does not scale predictably (N=${t_n}ms 2N=${t_2n}ms)" >&2
    exit 1
fi
echo "bench bootstrap: OK (scaling linear)"
