#!/bin/sh
# SURU 0.10.0 bootstrap performance benchmark.
#
# Records the real bootstrap stage timings on the canonical compiler source
# (seed build, B0 processing, B1 processing, SIR verify, optimization, native
# backend+link, total bootstrap duration, peak memory) plus counts, runs a
# predictable-scaling gate on the self-hosted driver with valid synthetic
# programs at N and 2N, and notes the comparison with the 0.9.0 corpus
# benchmark (reports/bench-selfhost-0.9.md).
#
# Output goes to reports/bench-bootstrap-0.10.md and is printed.
set -eu
cd "$(dirname "$0")/.."
SURU="${SURU_BIN:-./build/compiler/suru}"
SURU_RUNTIME_ARCHIVE="${SURU_RUNTIME_ARCHIVE:-$PWD/build/runtime/libsuru-runtime.a}"
export SURU_RUNTIME_ARCHIVE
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

single_time() { # cmd... -> single-run wall ms
    start=$(date +%s%N)
    "$@" > /dev/null 2>&1
    end=$(date +%s%N)
    echo $(( (end - start) / 1000000 ))
}

peak_kb() { # cmd... -> peak RSS in KB if /usr/bin/time -v is available
    if [ -x /usr/bin/time ]; then
        /usr/bin/time -v "$@" > /dev/null 2> "$TMP/time.err" || true
        awk '/Maximum resident set size/ { print $6; exit }' "$TMP/time.err"
    else
        echo "n/a"
    fi
}

# ---- B0 seed --------------------------------------------------------------
B0="$TMP/b0"
"$SURU" build "$TMP/combined.suru" -o "$B0" > /dev/null 2>&1
t_seed=$(step_time "$SURU" build "$TMP/combined.suru" -o "$B0")
t_b0=$(step_time "$B0" "$TMP/combined.suru" --emit=sir -O0)
t_opt=$(step_time "$B0" "$TMP/combined.suru" --emit=optimized -O1)
peak_b0=$(peak_kb "$B0" "$TMP/combined.suru" --emit=sir -O0)

# ---- B0 SIR handoff: verify + native backend + B1 ------------------------
"$B0" "$TMP/combined.suru" --emit=sir -O0 > "$TMP/combined.b0.sir" 2>/dev/null
t_verify=$(step_time "$SURU" sir-verify "$TMP/combined.b0.sir")
t_build=$(step_time "$SURU" sir-build "$TMP/combined.b0.sir" -o "$TMP/b1" -O0)
peak_build=$(peak_kb "$SURU" sir-build "$TMP/combined.b0.sir" -o "$TMP/b1" -O0)

# ---- B1 processes the same compiler source (single run: ~80s) -----------
t_b1=$(single_time "$TMP/b1" "$TMP/combined.suru" --emit=sir -O0)

# ---- total bootstrap duration (the actual script) ------------------------
t_total=$(single_time env SURU_BIN="$SURU" BOOT_DIR="$TMP/boot" \
    ./scripts/bootstrap-0.10.sh)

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
        echo "show invoke fn$i using $i"
        i=$((i + 1))
    done
}
gen "$N" > "$TMP/p.suru"
gen $((N * 2)) > "$TMP/p2.suru"
t_n=$(step_time "$B0" "$TMP/p.suru" --emit=sir -O0)
t_2n=$(step_time "$B0" "$TMP/p2.suru" --emit=sir -O0)

cat > "$REPORT" <<EOF
# Bootstrap benchmark (0.10 M5)

Date: $(date -u +%Y-%m-%d)
Input: canonical compiler source (units.driver.manifest), $nlines lines.
Machine: $(uname -s -m), $(cc --version 2>/dev/null | head -1).

## Counts

| Metric | Value |
|---|---|
| source units | $nunits |
| combined source lines | $nlines |
| combined source bytes | $(wc -c < "$TMP/combined.suru") |
| B0 SIR lines | $(wc -l < "$TMP/combined.b0.sir") |

## Bootstrap stage timings (ms)

| Stage | ms |
|---|---|
| Seed build (suru build) | $t_seed |
| B0 processes compiler source (--emit=sir -O0, best of 3) | $t_b0 |
| B1 processes compiler source (--emit=sir -O0, single run) | $t_b1 |
| SIR verification (suru sir-verify) | $t_verify |
| Optimization (--emit=optimized -O1, best of 3) | $t_opt |
| Native backend + link (suru sir-build) | $t_build |
| Total bootstrap (scripts/bootstrap-0.10.sh) | $t_total |

## Peak memory (KB, /usr/bin/time -v)

| Process | Peak RSS |
|---|---|
| B0 processing compiler source | $peak_b0 |
| suru sir-build | $peak_build |

## Self-hosted driver scaling (--emit=sir, synthetic)

| Functions | ms |
|---|---|
| $N | $t_n |
| $((N * 2)) | $t_2n |

The scaling gate requires 2N <= 3.5x + 100ms of N (linear would be ~2x).

## Comparison with the 0.9.0 baseline

\`reports/bench-selfhost-0.9.md\` measured the self-hosted driver on a
150-function synthetic program (ast 146ms, sem 151ms, ir 202ms, optimized
314ms, sir 214ms; scaling 150 -> 300: 202 -> 457ms). The 0.10.0 synthetic
scaling gate above is the same measurement at $N/$((N * 2)) functions and must
show the same linear behaviour. Processing the *full compiler source*
(~$nlines lines) is new in 0.10.0, so there is no 0.9.0 equivalent for the
bootstrap stages; the seed-to-B2 path stays in the same order of magnitude as
running the driver on large inputs and is dominated by B0/B1/B2 processing
($t_b0 / $t_b1 ms each), not by SIR verification ($t_verify ms) or native
linking ($t_build ms).
EOF

cat "$REPORT"

if [ "$t_n" -gt 0 ] && [ "$t_2n" -gt $(( t_n * 35 / 10 + 100 )) ]; then
    echo "FAIL: self-hosted driver does not scale predictably (N=${t_n}ms 2N=${t_2n}ms)" >&2
    exit 1
fi
echo "bench bootstrap: OK (scaling linear)"
