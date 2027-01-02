#!/bin/sh
# SURU 0.21 bounded Map/Set, map.sorted_keys and collection provenance benchmark.
set -eu
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"
SURU_BIN="${SURU_BIN:-$ROOT/build/compiler/suru}"
DRIVER="${SELFHOST_DRIVER:-}"
TMP="$(mktemp -d /tmp/kilo/suru-bench-map-set-0_21.XXXXXX)"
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
    vary m as map{1 to 10, 2 to 20, 3 to 30, 4 to 40, 5 to 50, 6 to 60, 7 to 70, 8 to 80}
    hold n as map{1 to 10, 2 to 20, 3 to 30, 4 to 40, 5 to 50, 6 to 60, 7 to 70, 8 to 80}
    vary s as set{1, 2, 3, 4}
    hold t as set{5, 6, 7, 8, 9, 10}
    vary total as 0
    vary i as 0
    repeat while i below 2000
        set total to total plus (invoke length using m)
        set total to total plus (invoke get using m, 4)
        set total to total plus (invoke length using s)
        invoke replace using m, 4, 41
        invoke remove using m, 1
        invoke insert using m, 1, 10
        invoke add using s, 9
        invoke discard using s, 1
        invoke add using s, 1
        invoke discard using s, 9
        invoke contains using s, 2
        choose
            when m is n
                set total to total plus 1
        finish choose
        choose
            when s is t
                set total to total plus 1
        finish choose
        repeat each x in s
            set total to total plus 1
        finish repeat
        set i to i plus 1
    finish repeat
    hold u as invoke union using s, t
    hold x as invoke intersection using s, t
    hold d as invoke difference using s, t
    hold o as invoke sorted using s
    set total to total plus (invoke length using u)
    set total to total plus (invoke length using x)
    set total to total plus (invoke length using d)
    set total to total plus (invoke length using o)
    show total
finish weave
invoke drive
SURU

gen_map() {
    n="$1"; f="$2"
    {
        printf 'weave drive\n    hold m as map{'
        i=0
        while [ "$i" -lt "$n" ]; do
            [ "$i" -gt 0 ] && printf ', '
            printf '%d to %d' "$((i + 10))" "$((i * 2))"
            i=$((i + 1))
        done
        printf '}\n    show invoke length using m\n    show (invoke get using m, %d)\nfinish weave\ninvoke drive\n' "$((n - 1 + 10))"
    } > "$f"
}

gen_set() {
    n="$1"; f="$2"
    {
        printf 'weave drive\n    hold s as set{'
        i=0
        while [ "$i" -lt "$n" ]; do
            [ "$i" -gt 0 ] && printf ', '
            printf '%d' "$((i + 10))"
            i=$((i + 1))
        done
        printf '}\n    show invoke length using s\n    show invoke contains using s, %d\nfinish weave\ninvoke drive\n' "$((n - 1 + 10))"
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
echo "map_literal frame bytes: $(frame_bytes tests/bounded/programs/map_literal.suru)"
echo "set_literal frame bytes: $(frame_bytes tests/bounded/programs/set_literal.suru)"
echo "set_algebra frame bytes: $(frame_bytes tests/bounded/programs/set_algebra.suru)"
echo "set_sorted frame bytes: $(frame_bytes tests/bounded/programs/set_sorted.suru)"
echo "map_sorted_keys frame bytes: $(frame_bytes tests/bounded/programs/map_sorted_keys.suru)"
for n in 8 100 1000; do
    gen_map "$n" "$TMP/map_$n.suru"
    cms=$(best_build_c "$TMP/map_$n.suru" "$TMP/map_$n.cbin")
    sms=$(best_emit "$TMP/map_$n.suru" "$TMP/map_$n.ll")
    echo "map literal N=$n: C build ${cms} ms, SURU emit ${sms} ms"
    gen_set "$n" "$TMP/set_$n.suru"
    cms=$(best_build_c "$TMP/set_$n.suru" "$TMP/set_$n.cbin")
    sms=$(best_emit "$TMP/set_$n.suru" "$TMP/set_$n.ll")
    echo "set literal N=$n: C build ${cms} ms, SURU emit ${sms} ms"
done
if nm "$TMP/wc.bin" 2>/dev/null | grep -qE 'suru_runtime_|suru_text_|suru_list_|suru_map_|suru_set_|suru_retain$|suru_release$'; then
    echo "legacy symbol audit: FAIL"
else
    echo "legacy symbol audit: clean"
fi
if nm -u "$RT" 2>/dev/null | grep -qE ' U (malloc|calloc|realloc|free)$'; then
    echo "bounded archive heap audit: FAIL"
else
    echo "bounded archive heap audit: clean"
fi
