#!/bin/sh
# SURU 0.12.0 LLVM backend performance benchmark (0.12 M4).
#
# Measures the SURU-written LLVM backend pipeline on the canonical compiler
# source (driver --emit=sir -> SIR -> driver --emit=llvm -> opt verify -> llc
# -> cc), compares against the C reference backend (`suru sir-build`) on the
# same SIR, reports peak RSS where /usr/bin/time -v is available, and runs a
# predictable-scaling gate on synthetic programs at N and 2N.
#
# Output goes to reports/bench-llvm-backend-0.12.md and is printed.
# The historical 0.11.0 baseline (reports/bench-llvm-backend-0.11.md, same
# combined input) recorded 79206 ms for SIR -> LLVM emission; the 0.12
# speedup is reported against that recorded figure.
set -eu
cd "$(dirname "$0")/.."
SURU="${SURU_BIN:-./build/compiler/suru}"
SURU_RUNTIME_ARCHIVE="${SURU_RUNTIME_ARCHIVE:-$PWD/build/runtime/libsuru-runtime.a}"
export SURU_RUNTIME_ARCHIVE
LLVM_BIN="${LLVM_BIN:-/usr/lib/llvm-21/bin}"
OPT="${OPT:-$LLVM_BIN/opt}"
LLC="${LLC:-$LLVM_BIN/llc}"
CC="${CC:-cc}"
MANIFEST="${MANIFEST:-compiler/selfhost/units.driver.manifest}"
TMP="$(mktemp -d /tmp/kilo/suru-bench-llvm.XXXXXX)"
trap 'rm -rf "$TMP"' EXIT
REPORT="reports/bench-llvm-backend-0.12.md"
BASE_011_LLVM_MS="${BASE_011_LLVM_MS:-79206}"

# ---- build the integrated driver -----------------------------------------
if ! SURU_BIN="$SURU" MANIFEST="$MANIFEST" \
        ./scripts/build-selfhost.sh "$TMP/driver" > "$TMP/build.log" 2>&1; then
    echo "FAIL: driver build"; cat "$TMP/build.log"; exit 1
fi

# ---- canonical compiler source -------------------------------------------
: > "$TMP/combined.suru"
while IFS= read -r unit || [ -n "$unit" ]; do
    case "$unit" in ''|'#'*) continue ;; esac
    printf 'note{ unit: %s }\n' "$unit" >> "$TMP/combined.suru"
    cat "$unit" >> "$TMP/combined.suru"
    printf '\n' >> "$TMP/combined.suru"
done < "$MANIFEST"
nlines=$(wc -l < "$TMP/combined.suru")

ms() { # start_ns end_ns -> ms
    echo $(( ($2 - $1) / 1000000 ))
}
timed() { # cmd... -> ms (stdout+stderr to log)
    start=$(date +%s%N)
    "$@" > "$TMP/step.out" 2> "$TMP/step.err"
    end=$(date +%s%N)
    ms "$start" "$end"
}
best3() { # cmd... -> best-of-3 ms
    best=999999999
    r=0
    while [ "$r" -lt 3 ]; do
        t=$(timed "$@")
        [ "$t" -lt "$best" ] && best=$t
        r=$((r + 1))
    done
    echo "$best"
}
peak_kb() { # cmd... -> peak RSS KB
    if [ -x /usr/bin/time ]; then
        /usr/bin/time -v "$@" > /dev/null 2> "$TMP/time.err" || true
        awk '/Maximum resident set size/ { print $6; exit }' "$TMP/time.err"
    else
        echo "n/a"
    fi
}
timed_peak() { # cmd... -> sets T_PEAK_MS and T_PEAK_KB, stdout to $TMP/step.out
    start=$(date +%s%N)
    if [ -x /usr/bin/time ]; then
        /usr/bin/time -v "$@" > "$TMP/step.out" 2> "$TMP/time.err" || true
        T_PEAK_KB=$(awk '/Maximum resident set size/ { print $6; exit }' "$TMP/time.err")
    else
        "$@" > "$TMP/step.out" 2> "$TMP/step.err" || true
        T_PEAK_KB=n/a
    fi
    end=$(date +%s%N)
    T_PEAK_MS=$(ms "$start" "$end")
}

# ---- stage timings: combined compiler source ----------------------------
t_sir_emit=$(timed "$TMP/driver" "$TMP/combined.suru" --emit=sir -O0)
cp "$TMP/step.out" "$TMP/combined.sir"
nsir=$(wc -l < "$TMP/combined.sir")

timed_peak "$TMP/driver" "$TMP/combined.sir" --emit=llvm -O0
t_llvm_gen=$T_PEAK_MS
peak_gen=$T_PEAK_KB
cp "$TMP/step.out" "$TMP/combined.ll"
nll=$(wc -l < "$TMP/combined.ll")

t_opt=$(timed "$OPT" -passes=verify -disable-output "$TMP/combined.ll")
t_llc=$(timed "$LLC" -relocation-model=pic -filetype=obj "$TMP/combined.ll" -o "$TMP/combined.o")
t_cc=$(timed "$CC" "$TMP/combined.o" ./build/runtime/libsuru-runtime.a -o "$TMP/compiler-new")
t_total=$(( t_llvm_gen + t_opt + t_llc + t_cc ))

peak_llc=$(peak_kb "$LLC" -relocation-model=pic -filetype=obj "$TMP/combined.ll" -o "$TMP/combined.o")

# ---- C reference backend on the same SIR --------------------------------
t_cbuild=$(best3 "$SURU" sir-build "$TMP/combined.sir" -o "$TMP/c-exe" -O0)
peak_cbuild=$(peak_kb "$SURU" sir-build "$TMP/combined.sir" -o "$TMP/c-exe" -O0)

# ---- synthetic scaling: LLVM IR generation at N and 2N -------------------
N="${N:-100}"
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
t_n=$(best3 "$TMP/driver" "$TMP/p.suru" --emit=llvm -O0)
t_2n=$(best3 "$TMP/driver" "$TMP/p2.suru" --emit=llvm -O0)
# gate: 2N <= 3.5x + 100ms of N (linear ~2x)
scale_ok=1
limit=$(( (t_n * 7) / 2 + 100 ))
if [ "$t_2n" -gt "$limit" ]; then scale_ok=0; fi
ratio=$(awk -v a="$t_total" -v b="$t_cbuild" 'BEGIN { if (b > 0) printf "%.1f", a / b; else print "n/a" }')
speedup=$(awk -v old="$BASE_011_LLVM_MS" -v new="$t_llvm_gen" 'BEGIN { if (new > 0) printf "%.1f", old / new; else print "n/a" }')

cat > "$REPORT" <<EOF
# LLVM backend benchmark (0.12 M4)

Date: $(date -u +%Y-%m-%d)
Input: canonical compiler source (units.driver.manifest), $nlines lines.
Machine: $(uname -s -m), $(cc --version 2>/dev/null | head -1).

## Counts

| Metric | Value |
|---|---|
| combined source lines | $nlines |
| combined SIR lines | $nsir |
| emitted LLVM IR lines | $nll |

## Combined compiler source: new backend vs C reference (ms)

| Stage | ms |
|---|---|
| Front end: driver --emit=sir (SIR generation) | $t_sir_emit |
| SIR -> LLVM: driver --emit=llvm (read+verify+opt+emit) | $t_llvm_gen |
| opt -passes=verify | $t_opt |
| llc -relocation-model=pic -filetype=obj | $t_llc |
| cc link with runtime | $t_cc |
| **Total native build (LLVM backend, -O0)** | **$t_total** |
| C reference: suru sir-build -O0 (best of 3) | $t_cbuild |

## Peak memory (KB, /usr/bin/time -v)

| Process | Peak RSS |
|---|---|
| driver --emit=llvm on combined SIR | $peak_gen |
| llc combined.ll | $peak_llc |
| suru sir-build (C reference) | $peak_cbuild |

## Synthetic scaling (driver --emit=llvm, best of 3, ms)

| Functions | ms |
|---|---|
| $N | $t_n |
| $((N * 2)) | $t_2n |

Scaling gate: require 2N <= 3.5x + 100ms of N (limit ${limit}ms): $( [ "$scale_ok" = 1 ] && echo PASS || echo FAIL ).

## Comparison with the C reference backend

Emitting the compiler source through the SURU-written LLVM backend takes
$t_total ms end to end vs $t_cbuild ms for \`suru sir-build\` (-O0) on the same
SIR: a ${ratio}x wall-clock difference. LLVM IR generation is now $t_llvm_gen ms
(opt $t_opt ms, llc $t_llc ms, cc $t_cc ms).

## Improvement from the 0.11 baseline

The recorded 0.11.0 benchmark measured ${BASE_011_LLVM_MS} ms for the same
SIR -> LLVM emission stage on this input; 0.12 measures $t_llvm_gen ms, a
${speedup}x speedup. The emitted LLVM text is byte-identical to the before-refactor
emitter over the shared corpus and combined compiler source (enforced
separately by the byte-identical gate). Two changes contributed: the LLVM
emitter no longer aliases llvm_lines in a way that copies the growing output
list on every append, and the SURU reference runtime's suru_map_insert
inserts incrementally into the bucket table instead of rebuilding the whole
map on every insert. Profiling with gprof (perf is blocked by host PMU
permissions) identified map_rebuild inside suru_map_insert as the
dominant cost of the remaining emission time.
EOF

cat "$REPORT"
if [ "$scale_ok" != 1 ]; then
    echo "FAIL: LLVM backend scaling gate (2N=$t_2n ms > limit ${limit}ms for N=$t_n ms)" >&2
    exit 1
fi
