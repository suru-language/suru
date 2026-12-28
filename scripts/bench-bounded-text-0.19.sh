#!/bin/sh
# SURU 0.19 bounded List of Text benchmark/measurements.
set -eu
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"
SURU_BIN="${SURU_BIN:-$ROOT/build/compiler/suru}"
DRIVER="${SELFHOST_DRIVER:-}"
TMP="$(mktemp -d /tmp/kilo/suru-bench-list-text.XXXXXX)"
trap 'rm -rf "$TMP"' EXIT
RT="$ROOT/build/runtime/libsuru-bounded-runtime.a"
if [ -z "$DRIVER" ]; then
    DRIVER="$TMP/driver"
    SURU_BIN="$SURU_BIN" \
    SURU_RUNTIME_ARCHIVE="${SURU_RUNTIME_ARCHIVE:-$ROOT/build/runtime/libsuru-runtime.a}" \
    MANIFEST=compiler/selfhost/units.driver.manifest \
        ./scripts/build-selfhost.sh "$DRIVER" > "$TMP/driver.log" 2>&1
fi

cat > "$TMP/workload.suru" <<'SURU'
weave drive
    vary a as list{text{a}, text{café}, text{😀}, text{d}, text{e}, text{f}, text{g}, text{h}}
    hold b as list{text{a}, text{café}, text{😀}, text{d}, text{e}, text{f}, text{g}, text{h}}
    vary total as 0
    vary i as 0
    repeat while i below 2000
        set total to total plus (invoke length using a)
        hold v as a at 1
        set total to total plus (invoke length using v)
        invoke replace using a, 2, text{z}
        invoke remove using a, 0
        invoke append using a, text{a}
        choose
            when a is b
                set total to total plus 1
        finish choose
        repeat each x in a
            set total to total plus (invoke length using x)
        finish repeat
        set i to i plus 1
    finish repeat
    show total
finish weave
invoke drive
SURU

gen_list() {
    n="$1"; f="$2"
    {
        printf 'weave drive\n    hold xs as list{'
        i=0
        while [ "$i" -lt "$n" ]; do
            [ "$i" -gt 0 ] && printf ', '
            printf 'text{e%d}' "$i"
            i=$((i + 1))
        done
        printf '}\n    show invoke length using xs\n    show (xs at %d)\nfinish weave\ninvoke drive\n' "$((n - 1))"
    } > "$f"
}

now_ms() { echo $(( $(date +%s%N) / 1000000 )); }
best_build_c() {
    best=999999; n=0
    while [ "$n" -lt 3 ]; do
        t0=$(now_ms)
        "$SURU_BIN" build "$1" --bounded -o "$2" >/dev/null 2>&1
        t1=$(now_ms)
        [ $((t1 - t0)) -lt "$best" ] && best=$((t1 - t0))
        n=$((n + 1))
    done
    echo "$best"
}
best_emit() {
    best=999999; n=0
    while [ "$n" -lt 3 ]; do
        t0=$(now_ms)
        "$DRIVER" "$1" --emit=llvm --bounded > "$2" 2>/dev/null
        t1=$(now_ms)
        [ $((t1 - t0)) -lt "$best" ] && best=$((t1 - t0))
        n=$((n + 1))
    done
    echo "$best"
}
best_run() {
    best=999999; n=0
    while [ "$n" -lt 3 ]; do
        t0=$(now_ms)
        "$1" >/dev/null 2>&1
        t1=$(now_ms)
        [ $((t1 - t0)) -lt "$best" ] && best=$((t1 - t0))
        n=$((n + 1))
    done
    echo "$best"
}
rss_kb() {
    /usr/bin/time -v "$1" >/dev/null 2> "$TMP/rss.txt" || true
    awk -F': ' '/Maximum resident set size/ {print $2}' "$TMP/rss.txt"
}
frame_bytes() {
    lo=1; hi=1048576
    while [ "$lo" -lt "$hi" ]; do
        mid=$(((lo + hi) / 2))
        if "$SURU_BIN" build "$1" --bounded --bounded-stack-limit=$mid -o "$TMP/fb.bin" >/dev/null 2>&1; then
            hi=$mid
        else
            lo=$((mid + 1))
        fi
    done
    echo "$lo"
}

W="$TMP/workload.suru"
"$SURU_BIN" build "$W" --bounded -o "$TMP/wc.bin" >/dev/null
echo "workload output: $("$TMP/wc.bin")"
echo "C bounded build ms (best of 3): $(best_build_c "$W" "$TMP/wc2.bin")"
echo "SURU emit ms (best of 3): $(best_emit "$W" "$TMP/w.ll")"
/usr/lib/llvm-21/bin/opt -passes=verify -disable-output "$TMP/w.ll"
/usr/lib/llvm-21/bin/llc -relocation-model=pic -filetype=obj "$TMP/w.ll" -o "$TMP/w.o"
cc "$TMP/w.o" "$RT" -o "$TMP/ws.bin"
echo "SURU native output: $("$TMP/ws.bin")"
echo "C bounded native run ms (best of 3): $(best_run "$TMP/wc.bin")"
echo "SURU bounded native run ms (best of 3): $(best_run "$TMP/ws.bin")"
echo "C bounded native RSS KB: $(rss_kb "$TMP/wc.bin")"
echo "LLVM IR lines: $(wc -l < "$TMP/w.ll")"
echo "workload stack frame bytes: $(frame_bytes "$W")"
"$SURU_BIN" build "$W" -o "$TMP/wleg.bin" >/dev/null 2>&1 || { echo "legacy build failed"; exit 1; }
echo "legacy native output: $("$TMP/wleg.bin")"
echo "legacy native run ms (best of 3): $(best_run "$TMP/wleg.bin")"
echo "legacy native RSS KB: $(rss_kb "$TMP/wleg.bin")"
echo "text_list_empty frame bytes: $(frame_bytes tests/bounded/programs/text_list_empty.suru)"
echo "text_list_literal frame bytes: $(frame_bytes tests/bounded/programs/text_list_literal.suru)"
for n in 8 100 1000; do
    gen_list "$n" "$TMP/list_$n.suru"
    cms=$(best_build_c "$TMP/list_$n.suru" "$TMP/list_$n.cbin")
    sms=$(best_emit "$TMP/list_$n.suru" "$TMP/list_$n.ll")
    echo "list literal N=$n: C build ${cms} ms, SURU emit ${sms} ms"
done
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
