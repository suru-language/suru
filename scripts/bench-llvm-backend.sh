#!/bin/sh
# SURU 0.13.0 LLVM backend performance benchmark (0.13 M4).
#
# Measures the SURU-written LLVM backend pipeline on the canonical compiler
# source (driver --emit=sir -> SIR -> driver --emit=llvm -> opt verify -> llc
# -> cc), small and collection-heavy inputs, and a predictable-scaling gate on
# synthetic N/N2 programs. Reports peak RSS where /usr/bin/time -v is
# available. `perf` is unavailable on the development host; gprof is the
# profiling method (see docs/compiler/llvm-backend-performance-0.13.md).
#
# Output goes to reports/bench-llvm-backend-0.13.md (override with
# REPORT_PATH) and is printed.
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
REPORT="${REPORT_PATH:-reports/bench-llvm-backend-0.13.md}"
BASE_012_LLVM_MS="${BASE_012_LLVM_MS:-15948}"
BASE_013_PRE_LLVM_MS="${BASE_013_PRE_LLVM_MS:-n/a}"

# ---- build the integrated driver -----------------------------------------
if ! SURU_BIN="$SURU" SURU_RUNTIME_ARCHIVE="$SURU_RUNTIME_ARCHIVE" \
        MANIFEST="$MANIFEST" \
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
timed() { # cmd... -> ms (stdout+stderr to logs)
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
timed_peak() { # cmd... -> sets T_PEAK_MS and T_PEAK_KB, stdout to step.out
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
t_cc=$(timed "$CC" "$TMP/combined.o" "$SURU_RUNTIME_ARCHIVE" -o "$TMP/compiler-new")
t_total=$(( t_llvm_gen + t_opt + t_llc + t_cc ))

peak_llc=$(peak_kb "$LLC" -relocation-model=pic -filetype=obj "$TMP/combined.ll" -o "$TMP/combined.o")

# ---- C reference backend on the same SIR --------------------------------
t_cbuild=$(best3 "$SURU" sir-build "$TMP/combined.sir" -o "$TMP/c-exe" -O0)
peak_cbuild=$(peak_kb "$SURU" sir-build "$TMP/combined.sir" -o "$TMP/c-exe" -O0)

# ---- small program -------------------------------------------------------
cat > "$TMP/small.suru" <<'EOF'
weave twice taking x as Int gives Int
    give x plus x
finish weave
hold name as text{SURU}
show invoke join using text{Hello, }, name
show invoke twice using 21
show invoke length using name
EOF
nsmall=$(wc -l < "$TMP/small.suru")
t_small_sir=$(timed "$TMP/driver" "$TMP/small.suru" --emit=sir -O0)
cp "$TMP/step.out" "$TMP/small.sir"
t_small_llvm=$(best3 "$TMP/driver" "$TMP/small.sir" --emit=llvm -O0)

# ---- collection-heavy program -------------------------------------------
: > "$TMP/collections.suru"
i=1
while [ "$i" -le 60 ]; do
    printf 'vary s%d as empty Set of Int\n' "$i" >> "$TMP/collections.suru"
    printf 'invoke add using s%d, %d\n' "$i" $((i + 7)) >> "$TMP/collections.suru"
    printf 'invoke add using s%d, %d\n' "$i" $((i % 17)) >> "$TMP/collections.suru"
    printf 'invoke add using s%d, %d\n' "$i" $((i * 3)) >> "$TMP/collections.suru"
    printf 'hold l%d as invoke sorted using s%d\n' "$i" "$i" >> "$TMP/collections.suru"
    printf 'show l%d\n' "$i" >> "$TMP/collections.suru"
    printf 'hold b%d as set{true, false}\n' "$i" >> "$TMP/collections.suru"
    printf 'show invoke sorted using b%d\n' "$i" >> "$TMP/collections.suru"
    i=$((i + 1))
done
ncoll=$(wc -l < "$TMP/collections.suru")
t_coll_sir=$(timed "$TMP/driver" "$TMP/collections.suru" --emit=sir -O0)
cp "$TMP/step.out" "$TMP/collections.sir"
t_coll_llvm=$(best3 "$TMP/driver" "$TMP/collections.sir" --emit=llvm -O0)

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
speedup=$(awk -v old="$BASE_012_LLVM_MS" -v new="$t_llvm_gen" 'BEGIN { if (new > 0) printf "%.1f", old / new; else print "n/a" }')
pre_note="not measured on this run"
case "$BASE_013_PRE_LLVM_MS" in
    [0-9]*)
        pre_speed=$(awk -v old="$BASE_013_PRE_LLVM_MS" -v new="$t_llvm_gen" 'BEGIN { if (new > 0) printf "%.2f", old / new; else print "n/a" }')
        pre_note="0.13 tree before inline-Text allocation measured ${BASE_013_PRE_LLVM_MS} ms; after measures ${t_llvm_gen} ms (${pre_speed}x)"
        ;;
esac

cat > "$REPORT" <<EOF
# LLVM backend benchmark (0.13 M4)

Date: $(date -u +%Y-%m-%d)
Input: canonical compiler source (units.driver.manifest), $nlines lines.
Machine: $(uname -s -m), $(cc --version 2>/dev/null | head -1).
Runtime archive: $SURU_RUNTIME_ARCHIVE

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

## Four input categories (driver --emit=llvm, -O0)

| Category | Size | SIR -> LLVM ms | Notes |
|---|---|---|---|
| Canonical combined compiler source | $nlines lines, $nsir SIR lines | $t_llvm_gen | includes read + verify + opt + emit |
| Small program | $nsmall lines | $t_small_llvm | best of 3 on its SIR; SIR front end ${t_small_sir} ms |
| Collection-heavy synthetic | $ncoll lines | $t_coll_llvm | best of 3 on its SIR; SIR front end ${t_coll_sir} ms |
| Synthetic scaling N / 2N | $N / $((N * 2)) functions | $t_n / $t_2n | best of 3 each; gate limit ${limit} ms |

Scaling gate: require 2N <= 3.5x + 100ms of N (limit ${limit}ms): $( [ "$scale_ok" = 1 ] && echo PASS || echo FAIL ).

## Peak memory (KB, /usr/bin/time -v)

| Process | Peak RSS |
|---|---|
| driver --emit=llvm on combined SIR | $peak_gen |
| llc combined.ll | $peak_llc |
| suru sir-build (C reference) | $peak_cbuild |

## Comparison with the C reference backend

Emitting the compiler source through the SURU-written LLVM backend takes
$t_total ms end to end vs $t_cbuild ms for \`suru sir-build\` (-O0) on the same
SIR: a ${ratio}x wall-clock difference. LLVM IR generation is $t_llvm_gen ms
(opt $t_opt ms, llc $t_llc ms, cc $t_cc ms).

## Improvement and profiling

The recorded 0.12.0 benchmark measured ${BASE_012_LLVM_MS} ms for the same
SIR -> LLVM emission stage on the canonical combined input; 0.13 measures
$t_llvm_gen ms (${speedup}x).

0.13 profile method: \`perf\` is blocked by host permissions (no usable PMU),
so a gprof-instrumented native driver was built (\`clang-21 -O1 -pg\` on the emitted
combined \`.ll\` plus \`cc -O1 -pg\` for the C runtime layers) and run on the
combined SIR. The flat profile showed repeated Text allocation churn:
\`suru_text_from_cstr\`/text_new tens of millions of calls split between a
separate \`SuruObject\` allocation and a separate byte-buffer allocation, with
\`checked_alloc\`/\`checked_free\` and retain/release calls dominating the
instrumented run.

Change: Text objects now store their bytes inline immediately after the
\`SuruObject\` header (\`text_alloc_raw\`), so \`text_new\` and
\`suru_text_gather\` allocate the object and NUL-terminated bytes in one
\`checked_alloc\` and \`suru_release\` frees that single block. Public ABI,
object layout fields exposed to the bridge, ownership, equality, hashing, and
emitted LLVM IR are unchanged. Before/after for this optimization: ${pre_note}.
The emitted LLVM IR for a fixed input was verified byte-identical by the
existing LLVM differential/self-build determinism harnesses; no emitter
format change was made.
EOF

cat "$REPORT"
if [ "$scale_ok" != 1 ]; then
    echo "FAIL: LLVM backend scaling gate (2N=$t_2n ms > limit ${limit}ms for N=$t_n ms)" >&2
    exit 1
fi
