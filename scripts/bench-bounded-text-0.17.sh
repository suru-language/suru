#!/bin/sh
# SURU 0.17 bounded Text benchmark/measurement harness.
# Collects compiler-time, native runtime, RSS, frame bytes, IR size and
# allocation-audit evidence for bounded Text on both pipelines.
set -eu
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"
SURU_BIN="${SURU_BIN:-$ROOT/build/compiler/suru}"
DRIVER="${SELFHOST_DRIVER:-}"
TMP="$(mktemp -d /tmp/kilo/suru-bench-text.XXXXXX)"
trap 'rm -rf "$TMP"' EXIT
RT="$ROOT/build/runtime/libsuru-bounded-runtime.a"

if [ -z "$DRIVER" ]; then
    DRIVER="$TMP/driver"
    SURU_BIN="$SURU_BIN" \
    SURU_RUNTIME_ARCHIVE="${SURU_RUNTIME_ARCHIVE:-$ROOT/build/runtime/libsuru-runtime.a}" \
    MANIFEST=compiler/selfhost/units.driver.manifest \
        ./scripts/build-selfhost.sh "$DRIVER" > "$TMP/driver.log" 2>&1
fi

cat > "$TMP/workload.suru" <<'EOF'
weave drive
    vary total as 0
    vary i as 0
    repeat while i below 2000
        repeat each ch in text{café😀!0123456789}
            set total to total plus (invoke length using ch)
        finish repeat
        set total to total plus (invoke length using (invoke join using text{ab}, text{cd}))
        set total to total plus (invoke length using (invoke text_of using i))
        set total to total plus (invoke length using (invoke at using text{café😀}, 4))
        set total to total plus (invoke length using text{literal-text})
        set i to i plus 1
    finish repeat
    show total
finish weave
invoke drive
EOF

now_ms() { echo $(( $(date +%s%N) / 1000000 )); }

best_build_c() {
    best=999999
    n=0
    while [ "$n" -lt 3 ]; do
        t0=$(now_ms)
        "$SURU_BIN" build "$1" --bounded -o "$2" > /dev/null 2>&1
        t1=$(now_ms)
        [ $((t1 - t0)) -lt "$best" ] && best=$((t1 - t0))
        n=$((n + 1))
    done
    echo "$best"
}

best_build_llvm() {
    best=999999
    n=0
    while [ "$n" -lt 3 ]; do
        t0=$(now_ms)
        "$DRIVER" "$1" --emit=llvm --bounded > "$3" 2> /dev/null
        t1=$(now_ms)
        [ $((t1 - t0)) -lt "$best" ] && best=$((t1 - t0))
        n=$((n + 1))
    done
    echo "$best"
}

best_run() {
    best=999999
    n=0
    while [ "$n" -lt 3 ]; do
        t0=$(now_ms)
        "$1" > /dev/null 2>&1
        t1=$(now_ms)
        [ $((t1 - t0)) -lt "$best" ] && best=$((t1 - t0))
        n=$((n + 1))
    done
    echo "$best"
}

rss_kb() {
    /usr/bin/time -v "$1" > /dev/null 2> "$TMP/rss.txt" || true
    awk -F': ' '/Maximum resident set size/ {print $2}' "$TMP/rss.txt"
}

frame_bytes() {
    lo=1
    hi=1048576
    while [ "$lo" -lt "$hi" ]; do
        mid=$(( (lo + hi) / 2 ))
        if "$SURU_BIN" build "$1" --bounded --bounded-stack-limit=$mid -o "$TMP/fb.bin" > /dev/null 2>&1; then
            hi=$mid
        else
            lo=$((mid + 1))
        fi
    done
    echo "$lo"
}

W="$TMP/workload.suru"
"$SURU_BIN" build "$W" --bounded -o "$TMP/w.bin" > /dev/null
want=$("$TMP/w.bin")
echo "workload output: $want"
echo "C bounded build ms (best of 3): $(best_build_c "$W" "$TMP/wc.bin")"
echo "SURU emit ms (best of 3): $(best_build_llvm "$W" "$TMP/w.ll" "$TMP/w.ll")"
/usr/lib/llvm-21/bin/opt -passes=verify -disable-output "$TMP/w.ll"
/usr/lib/llvm-21/bin/llc -relocation-model=pic -filetype=obj "$TMP/w.ll" -o "$TMP/w.o"
cc "$TMP/w.o" "$RT" -o "$TMP/ws.bin"
echo "SURU native output: $("$TMP/ws.bin")"
echo "C bounded native run ms (best of 3): $(best_run "$TMP/wc.bin")"
echo "SURU bounded native run ms (best of 3): $(best_run "$TMP/ws.bin")"
echo "C bounded native RSS KB: $(rss_kb "$TMP/wc.bin")"
echo "LLVM IR lines: $(wc -l < "$TMP/w.ll")"
echo "workload stack frame bytes: $(frame_bytes "$W")"
echo "text_join frame bytes: $(frame_bytes tests/bounded/programs/text_join.suru)"
echo "text_join_chain frame bytes: $(frame_bytes tests/bounded/programs/text_join_chain.suru)"

# Legacy comparison (same workload, default reference-counted Text path).
"$SURU_BIN" build "$W" -o "$TMP/wleg.bin" > /dev/null 2>&1 || { echo "legacy build failed"; exit 1; }
echo "legacy native output: $("$TMP/wleg.bin")"
echo "legacy native run ms (best of 3): $(best_run "$TMP/wleg.bin")"
echo "legacy native RSS KB: $(rss_kb "$TMP/wleg.bin")"

# Strict bounded binary must not reference legacy Text/runtime symbols.
if nm "$TMP/wc.bin" 2>/dev/null | grep -qE 'suru_runtime_|suru_text_|suru_list_|suru_retain$|suru_release$'; then
    echo "legacy symbol audit: FAIL"
else
    echo "legacy symbol audit: clean"
fi
if nm -u "$RT" 2>/dev/null | grep -qE ' U (malloc|calloc|realloc|free)$'; then
    echo "bounded archive heap audit: FAIL"
else
    echo "bounded archive heap audit: clean"
fi
