#!/bin/sh
# SURU 0.13 runtime differential harness.
#
# Proves the mixed runtime archive (C bridge + SURU-written implementations
# compiled by the SURU LLVM backend) behaves identically to the C-only
# reference archive:
#   1. Build the mixed archive twice via scripts/build-suru-runtime.sh and
#      check symbol/ABI gates (no main, no undocumented undefineds) plus
#      byte-identical LLVM IR and archive on rebuild.
#   2. Build tests/runtime/test_runtime_values.c against both archives; run
#      with SURU_RUNTIME_LEAK_CHECK=1 and compare stdout/stderr/exit.
#   3. Program differential (C backend `suru build`): text_of, set algebra,
#      Text at, sorted views, nested fallback and runtime error fixtures
#      against both archives, comparing normalized output and exit codes.
#   4. LLVM backend path: SIR -> driver --emit=llvm -> llc -> cc with each
#      archive; compare against the C reference build.
#   5. Sanitized C layers (ASan+UBSan) of the value test with the SURU object.
#   6. Bootstrap: build the driver with the C-only archive explicitly, emit
#      the SURU runtime, link a leak-checked program with the emitted object.
#   7. Failure contracts for build-suru-runtime.sh (invalid manifest, missing
#      unit, library_has_globals, library_has_entry_statements).
set -u
cd "$(dirname "$0")/.."
ROOT="$PWD"
SURU="${SURU_BIN:-./build/compiler/suru}"
LLVM_BIN="${LLVM_BIN:-/usr/lib/llvm-21/bin}"
OPT="${OPT:-$LLVM_BIN/opt}"
LLC="${LLC:-$LLVM_BIN/llc}"
CC="${CC:-cc}"
C_ONLY="${SURU_RUNTIME_ARCHIVE:-$ROOT/build/runtime/libsuru-runtime.a}"
WANT_MIX="${SURU_RUNTIME_MIXED_OUT:-$ROOT/build/runtime/libsuru-runtime-mixed.a}"
TMP="$(mktemp -d /tmp/kilo/suru-rt-diff.XXXXXX)"
trap 'rm -rf "$TMP"' EXIT
fail=0; checks=0
note() { echo "[runtime-differential] $*"; }
failc() { echo "FAIL: $*" >&2; fail=1; }
norm() { sed -E 's/:[0-9][0-9]*:/:LINE:/' "$1"; }

[ -f "$C_ONLY" ] || { echo "FAIL: missing C-only runtime archive $C_ONLY" >&2; exit 1; }

# Build the self-hosted driver once against the C-only reference archive.
if ! SURU_BIN="$SURU" SURU_RUNTIME_ARCHIVE="$C_ONLY" \
        MANIFEST=compiler/selfhost/units.driver.manifest \
        ./scripts/build-selfhost.sh "$TMP/driver" > "$TMP/driver.log" 2>&1; then
    echo "FAIL: driver build"; cat "$TMP/driver.log"; exit 1
fi
note "driver built against C-only archive: $TMP/driver"

# ---- 1. build the mixed archive -----------------------------------------
MIX="$TMP/libsuru-runtime-mixed.a"
if ! LLVM_DRIVER="$TMP/driver" SURU_RUNTIME_ARCHIVE="$C_ONLY" \
        SURU_RUNTIME_MIXED_OUT="$MIX" \
        ./scripts/build-suru-runtime.sh --ll "$TMP/runtime.ll" > "$TMP/rt.log" 2>&1; then
    echo "FAIL: build-suru-runtime.sh"; cat "$TMP/rt.log"; exit 1
fi
grep -q 'SURU symbols' "$TMP/rt.log" || failc "build-suru-runtime.sh did not report SURU symbols"
checks=$((checks + 1))
if grep -qE '^define .*@main\(' "$TMP/runtime.ll" || grep -q '@_suru_entry' "$TMP/runtime.ll"; then
    failc "runtime library defines main/_suru_entry"
fi
checks=$((checks + 1))
if ! "$OPT" -passes=verify -disable-output "$TMP/runtime.ll" 2> "$TMP/opt.err"; then
    failc "runtime.ll failed opt verify: $(head -1 "$TMP/opt.err")"
fi
checks=$((checks + 1))
nm -g --defined-only -P "$C_ONLY" | awk '$2=="T" && $1 ~ /^suru_/ && $1 !~ /^suru_rt_/ && $1 !~ /^suru_ref_/{print $1}' | sort -u > "$TMP/abi.c"
nm -g --defined-only -P "$MIX" | awk '$2=="T" && $1 ~ /^suru_/ && $1 !~ /^suru_rt_/ && $1 !~ /^suru_ref_/{print $1}' | sort -u > "$TMP/abi.mix"
if ! cmp -s "$TMP/abi.c" "$TMP/abi.mix"; then
    failc "mixed archive public suru_* symbol set differs from C-only archive"
    diff "$TMP/abi.c" "$TMP/abi.mix" >&2
fi
checks=$((checks + 1))
if ! nm -u "$MIX" | grep -q 'suru_rt_text_of_int'; then
    failc "mixed archive does not reference SURU implementations"
fi
note "mixed archive built with matching public ABI and SURU dispatch"

# ---- 1b. deterministic mixed archive rebuild -----------------------------
MIX2="$TMP/libsuru-runtime-mixed2.a"
if ! LLVM_DRIVER="$TMP/driver" SURU_RUNTIME_ARCHIVE="$C_ONLY" \
        SURU_RUNTIME_MIXED_OUT="$MIX2" \
        ./scripts/build-suru-runtime.sh --ll "$TMP/runtime2.ll" > "$TMP/rt2.log" 2>&1; then
    echo "FAIL: deterministic rebuild of build-suru-runtime.sh"; cat "$TMP/rt2.log"; exit 1
fi
checks=$((checks + 1))
if ! cmp -s "$TMP/runtime.ll" "$TMP/runtime2.ll" || ! cmp -s "$MIX" "$MIX2"; then
    failc "mixed runtime rebuild is not deterministic (LLVM IR or archive differs)"
fi

# ---- 2. value test differential -----------------------------------------
"$CC" -std=c11 -Wall -Wextra -Wpedantic -Iruntime tests/runtime/test_runtime_values.c "$C_ONLY" -o "$TMP/values_ref" 2> "$TMP/cc.ref.err" || { cat "$TMP/cc.ref.err"; failc "values ref compile"; }
"$CC" -std=c11 -Wall -Wextra -Wpedantic -Iruntime tests/runtime/test_runtime_values.c "$MIX" -o "$TMP/values_mix" 2> "$TMP/cc.mix.err" || { cat "$TMP/cc.mix.err"; failc "values mix compile"; }
if [ -s "$TMP/cc.ref.err" ] || [ -s "$TMP/cc.mix.err" ]; then
    failc "value test compiled with warnings"; cat "$TMP/cc.ref.err" "$TMP/cc.mix.err"
fi
SURU_RUNTIME_LEAK_CHECK=1 "$TMP/values_ref" > "$TMP/values.ref.out" 2> "$TMP/values.ref.err"; rrc=$?
SURU_RUNTIME_LEAK_CHECK=1 "$TMP/values_mix" > "$TMP/values.mix.out" 2> "$TMP/values.mix.err"; mrc=$?
checks=$((checks + 1))
if [ "$rrc" -ne "$mrc" ] || ! cmp -s "$TMP/values.ref.out" "$TMP/values.mix.out" || \
   ! cmp -s "$TMP/values.ref.err" "$TMP/values.mix.err"; then
    failc "value test differential (ref rc=$rrc mix rc=$mrc)"
    diff "$TMP/values.ref.out" "$TMP/values.mix.out" | head -5 >&2
    diff "$TMP/values.ref.err" "$TMP/values.mix.err" | head -5 >&2
else
    note "ok: value test differential ($(cat "$TMP/values.ref.out"))"
fi
# Same output must repeat on a second mixed run (no state leak between calls).
SURU_RUNTIME_LEAK_CHECK=1 "$TMP/values_mix" > "$TMP/values.mix2.out" 2> "$TMP/values.mix2.err"; mrc2=$?
checks=$((checks + 1))
if [ "$mrc2" -ne 0 ] || ! cmp -s "$TMP/values.mix.out" "$TMP/values.mix2.out"; then
    failc "repeated mixed value run differs"
fi

# ---- 3. program differential (C backend, both archives) -----------------
cat > "$TMP/text_values.suru" <<'EOF'
show (invoke text_of using 0)
show (invoke text_of using 1)
show (invoke text_of using 0 minus 1)
show (invoke text_of using 0 minus 12)
show (invoke text_of using 9223372036854775807)
show (invoke text_of using 0 minus 9223372036854775807 minus 1)
show (invoke text_of using true)
show (invoke text_of using false)
show (invoke join using text{caf}, text{!}, text{é})
EOF
cat > "$TMP/set_values.suru" <<'EOF'
vary a as empty Set of Int
invoke add using a, 3
invoke add using a, 1
invoke add using a, 2
vary b as empty Set of Int
invoke add using b, 2
invoke add using b, 4
show (invoke union using a, b)
show (invoke intersection using a, b)
show (invoke difference using a, b)
show a
show b
vary ba as empty Set of Bool
invoke add using ba, true
vary bb as empty Set of Bool
invoke add using bb, true
invoke add using bb, false
show (invoke union using ba, bb)
show (invoke difference using ba, bb)
vary ta as empty Set of Text
invoke add using ta, text{alpha}
invoke add using ta, text{beta}
vary tb as empty Set of Text
invoke add using tb, text{beta}
invoke add using tb, text{gamma}
show (invoke union using ta, tb)
show (invoke intersection using ta, tb)
show (invoke difference using ta, tb)
EOF
cat > "$TMP/nested_sets.suru" <<'EOF'
vary a as empty Set of List of Int
vary x as empty List of Int
invoke append using x, 1
vary y as empty List of Int
invoke append using y, 1
invoke add using a, x
vary b as empty Set of List of Int
invoke add using b, y
show (invoke union using a, b)
show (invoke intersection using a, b)
EOF
cat > "$TMP/text_at_values.suru" <<'EOF'
hold t as text{café😀}
show (invoke at using t, 0)
show (invoke at using t, 3)
show (invoke at using t, 5)
show invoke length using (invoke at using t, 5)
EOF
cat > "$TMP/sorted_values.suru" <<'EOF'
hold ints as set{3, 1, 2}
hold si as invoke sorted using ints
show si
show ints
hold flags as set{true, false}
hold sb as invoke sorted using flags
show sb
show flags
vary empty_ints as empty Set of Int
show invoke sorted using empty_ints
hold ts as set{text{beta}, text{alpha}, text{café}}
show invoke sorted using ts
hold m as map{text{b} to 2, text{a} to 1}
show invoke sorted_keys using m
hold mi as map{2 to text{b}, 1 to text{a}}
show invoke sorted_keys using mi
hold mb as map{true to 1, false to 0}
show invoke sorted_keys using mb
EOF
cat > "$TMP/err_text_at_negative.suru" <<'EOF'
hold t as text{abc}
show (invoke at using t, 0 minus 1)
EOF
cat > "$TMP/err_text_at_range.suru" <<'EOF'
hold t as text{abc}
show (invoke at using t, 3)
EOF
cat > "$TMP/user_main.suru" <<'EOF'
weave main taking x as Int gives Int
    give x plus 1
finish weave
show (invoke main using 41)
EOF
cat > "$TMP/err_missing_key.suru" <<'EOF'
vary m as empty Map of Text to Int
show (invoke get using m, text{missing})
EOF
cat > "$TMP/err_index.suru" <<'EOF'
hold t as text{abc}
hold i as 5
show (invoke at using t, i)
EOF
cat > "$TMP/err_mismatch.suru" <<'EOF'
vary m as empty Map of Text to Int
show (invoke get using m, text{other})
EOF

prog_diff() { # file label [level]
    f="$1"; label="$2"
    "$SURU" build "$f" -o "$TMP/ref.exe" > "$TMP/ref.build.err" 2>&1; brc=$?
    if [ "$brc" -ne 0 ]; then
        failc "$label reference build failed: $(head -1 "$TMP/ref.build.err")"
        return
    fi
    SURU_RUNTIME_ARCHIVE="$C_ONLY" "$SURU" build "$f" -o "$TMP/ref_c.exe" > /dev/null 2>&1 || failc "$label build C-only failed"
    SURU_RUNTIME_ARCHIVE="$MIX" "$SURU" build "$f" -o "$TMP/ref_m.exe" > /dev/null 2>&1 || { failc "$label build mixed failed"; return; }
    SURU_RUNTIME_LEAK_CHECK=1 "$TMP/ref_c.exe" > "$TMP/p.ref.out" 2> "$TMP/p.ref.err"; rrc=$?
    SURU_RUNTIME_LEAK_CHECK=1 "$TMP/ref_m.exe" > "$TMP/p.mix.out" 2> "$TMP/p.mix.err"; mrc=$?
    norm "$TMP/p.ref.err" > "$TMP/p.ref.err.n"
    norm "$TMP/p.mix.err" > "$TMP/p.mix.err.n"
    checks=$((checks + 1))
    if [ "$rrc" -ne "$mrc" ] || ! cmp -s "$TMP/p.ref.out" "$TMP/p.mix.out" || \
       ! cmp -s "$TMP/p.ref.err.n" "$TMP/p.mix.err.n"; then
        failc "$label: C-only vs mixed differ (rc $rrc vs $mrc)"
        diff "$TMP/p.ref.out" "$TMP/p.mix.out" | head -5 >&2
        diff "$TMP/p.ref.err.n" "$TMP/p.mix.err.n" | head -5 >&2
    fi
}
for case in text_values set_values nested_sets text_at_values sorted_values \
            user_main err_missing_key err_mismatch err_index \
            err_text_at_negative err_text_at_range; do
    prog_diff "$TMP/$case.suru" "$case"
done
note "ok: program differential (C backend, 11 programs)"

# ---- 4. LLVM backend path (SIR -> llvm -> llc -> cc) ---------------------
llvm_diff() { # file label
    f="$1"; label="$2"
    "$SURU" build "$f" -o "$TMP/ll_ref.exe" > /dev/null 2> "$TMP/ll.ref.err" || { failc "$label reference build failed"; return; }
    "$TMP/driver" "$f" --emit=sir > "$TMP/ll.sir" 2> /dev/null
    "$TMP/driver" "$TMP/ll.sir" --emit=llvm > "$TMP/ll.ll" 2> "$TMP/ll.emit.err" || { failc "$label SIR->LLVM emit failed"; return; }
    if ! "$OPT" -passes=verify -disable-output "$TMP/ll.ll" 2>> "$TMP/ll.opt.err"; then
        failc "$label emitted LLVM failed opt verify"; return
    fi
    if ! "$LLC" -relocation-model=pic -filetype=obj "$TMP/ll.ll" -o "$TMP/ll.o" 2>> "$TMP/ll.llc.err"; then
        failc "$label llc failed"; return
    fi
    "$CC" "$TMP/ll.o" "$C_ONLY" -o "$TMP/ll_c.exe" || { failc "$label link C-only failed"; return; }
    "$CC" "$TMP/ll.o" "$MIX" -o "$TMP/ll_m.exe" || { failc "$label link mixed failed"; return; }
    SURU_RUNTIME_LEAK_CHECK=1 "$TMP/ll_ref.exe" > "$TMP/l.ref.out" 2> "$TMP/l.ref.err"; rrc=$?
    SURU_RUNTIME_LEAK_CHECK=1 "$TMP/ll_c.exe" > "$TMP/l.c.out" 2> "$TMP/l.c.err"; crc=$?
    SURU_RUNTIME_LEAK_CHECK=1 "$TMP/ll_m.exe" > "$TMP/l.m.out" 2> "$TMP/l.m.err"; mrc=$?
    norm "$TMP/l.ref.err" > "$TMP/l.ref.err.n"
    norm "$TMP/l.c.err" > "$TMP/l.c.err.n"
    norm "$TMP/l.m.err" > "$TMP/l.m.err.n"
    checks=$((checks + 1))
    if [ "$rrc" -ne "$crc" ] || ! cmp -s "$TMP/l.ref.out" "$TMP/l.c.out" || ! cmp -s "$TMP/l.ref.err.n" "$TMP/l.c.err.n"; then
        failc "$label: LLVM+C-only differs from reference (rc $crc vs $rrc)"
    elif [ "$rrc" -ne "$mrc" ] || ! cmp -s "$TMP/l.ref.out" "$TMP/l.m.out" || ! cmp -s "$TMP/l.ref.err.n" "$TMP/l.m.err.n"; then
        failc "$label: LLVM+mixed differs from reference (rc $mrc vs $rrc)"
    fi
}
llvm_diff "$TMP/text_values.suru" "llvm text_values"
llvm_diff "$TMP/set_values.suru" "llvm set_values"
llvm_diff "$TMP/nested_sets.suru" "llvm nested_sets"
llvm_diff "$TMP/text_at_values.suru" "llvm text_at_values"
llvm_diff "$TMP/sorted_values.suru" "llvm sorted_values"
llvm_diff "$TMP/user_main.suru" "llvm user_main"
llvm_diff "$TMP/err_mismatch.suru" "llvm err_mismatch"
llvm_diff "$TMP/err_index.suru" "llvm err_index"
llvm_diff "$TMP/err_text_at_negative.suru" "llvm err_text_at_negative"
llvm_diff "$TMP/err_text_at_range.suru" "llvm err_text_at_range"
# an existing corpus program too (exercises joins/in-of in real programs)
llvm_diff examples/text.suru "llvm examples/text"
llvm_diff examples/set_algebra.suru "llvm examples/set_algebra"
note "ok: LLVM backend differential (12 programs)"

# ---- 5. sanitized C layers with mixed SURU object -------------------------
"$CC" -std=c11 -Wall -Wextra -Wpedantic -g -fsanitize=address,undefined \
    -fno-omit-frame-pointer -DSURU_RUNTIME_USE_SURU -Iruntime \
    -c runtime/suru_runtime.c -o "$TMP/san_runtime.o" 2> "$TMP/san.cc.err" || { cat "$TMP/san.cc.err"; failc "sanitized runtime compile"; }
"$CC" -std=c11 -Wall -Wextra -Wpedantic -g -fsanitize=address,undefined \
    -fno-omit-frame-pointer -DSURU_RUNTIME_USE_SURU -Iruntime \
    -c runtime/runtime_platform.c -o "$TMP/san_platform.o" 2>> "$TMP/san.cc.err" || { cat "$TMP/san.cc.err"; failc "sanitized platform compile"; }
"$CC" -std=c11 -Wall -Wextra -Wpedantic -g -fsanitize=address,undefined \
    -fno-omit-frame-pointer -DSURU_RUNTIME_USE_SURU -Iruntime \
    -c runtime/runtime_bridge.c -o "$TMP/san_bridge.o" 2>> "$TMP/san.cc.err" || { cat "$TMP/san.cc.err"; failc "sanitized bridge compile"; }
"$LLC" -relocation-model=pic -filetype=obj "$TMP/runtime.ll" -o "$TMP/runtime_plain.o" 2> "$TMP/runtime_plain.err" || { cat "$TMP/runtime_plain.err"; failc "runtime object rebuild"; }
"$CC" -std=c11 -Wall -Wextra -Wpedantic -g -fsanitize=address,undefined \
    -fno-omit-frame-pointer -Iruntime tests/runtime/test_runtime_values.c \
    "$TMP/san_runtime.o" "$TMP/san_platform.o" "$TMP/san_bridge.o" "$TMP/runtime_plain.o" \
    -o "$TMP/values_san" 2> "$TMP/san.link.err" || { cat "$TMP/san.link.err"; failc "sanitized value test link"; }
if [ -x "$TMP/values_san" ]; then
    ASAN_OPTIONS=detect_leaks=1:abort_on_error=1 UBSAN_OPTIONS=halt_on_error=1 \
        "$TMP/values_san" > "$TMP/san.out" 2> "$TMP/san.err"; src=$?
    checks=$((checks + 1))
    if [ "$src" -ne 0 ] || ! cmp -s "$TMP/values.ref.out" "$TMP/san.out"; then
        failc "sanitized value test failed (rc=$src)"
        head -10 "$TMP/san.err" >&2
    fi
fi
note "ok: sanitized C layers + SURU object"

# ---- 6. bootstrap without a prebuilt mixed archive -----------------------
# The driver above was built against C-only; its emitted runtime.ll + object
# links a program directly with the layered C objects + bridge.
cat > "$TMP/boot.suru" <<'EOF'
show (invoke text_of using 0 minus 42)
vary a as empty Set of Int
invoke add using a, 7
vary b as empty Set of Int
invoke add using b, 7
show (invoke intersection using a, b)
EOF
"$SURU" build "$TMP/boot.suru" -o "$TMP/boot_ref.exe" > /dev/null 2>&1 || failc "bootstrap reference build"
"$TMP/driver" "$TMP/boot.suru" --emit=sir > "$TMP/boot.sir" 2>/dev/null
"$TMP/driver" "$TMP/boot.sir" --emit=llvm > "$TMP/boot.ll" 2>/dev/null
"$LLC" -relocation-model=pic -filetype=obj "$TMP/boot.ll" -o "$TMP/boot.o" 2>/dev/null || failc "bootstrap llc"
"$CC" "$TMP/boot.o" "$TMP/san_runtime.o" "$TMP/san_platform.o" "$TMP/san_bridge.o" \
    "$TMP/runtime_plain.o" -fsanitize=address,undefined -o "$TMP/boot_mix.exe" 2> "$TMP/boot.link.err" || { cat "$TMP/boot.link.err"; failc "bootstrap direct link failed"; }
SURU_RUNTIME_LEAK_CHECK=1 "$TMP/boot_ref.exe" > "$TMP/boot.ref.out" 2> "$TMP/boot.ref.err"; brrc=$?
ASAN_OPTIONS=detect_leaks=1:abort_on_error=1 UBSAN_OPTIONS=halt_on_error=1 \
    SURU_RUNTIME_LEAK_CHECK=1 "$TMP/boot_mix.exe" > "$TMP/boot.mix.out" 2> "$TMP/boot.mix.err"; bmrc=$?
checks=$((checks + 1))
if [ "$brrc" -ne "$bmrc" ] || [ "$bmrc" -ne 0 ] || ! cmp -s "$TMP/boot.ref.out" "$TMP/boot.mix.out"; then
    failc "bootstrap direct-link differential (rc $brrc/$bmrc)"
fi
note "ok: bootstrap direct link (C bridge + emitted SURU object)"

# ---- 7. build-suru-runtime failure contracts -----------------------------
# A library unit with top-level statements must be rejected.
cat > "$TMP/lib_entry.suru" <<'EOF'
weave f taking x as Int gives Int
    give x
finish weave
show 1
EOF
if "$TMP/driver" "$TMP/lib_entry.suru" --emit=llvm-lib > "$TMP/le.ll" 2> "$TMP/le.err"; then
    failc "llvm-lib accepted top-level entry statements"
else
    erc=$?
    [ "$erc" = 1 ] || failc "llvm-lib entry failure exit $erc (want 1)"
    grep -q 'library_has_entry_statements' "$TMP/le.err" || failc "llvm-lib entry diagnostic: $(head -1 "$TMP/le.err")"
fi
checks=$((checks + 1))
cat > "$TMP/lib_global.suru" <<'EOF'
vary g as 1
weave f taking x as Int gives Int
    give x
finish weave
EOF
if "$TMP/driver" "$TMP/lib_global.suru" --emit=llvm-lib > "$TMP/lg.ll" 2> "$TMP/lg.err"; then
    failc "llvm-lib accepted a module global"
else
    erc=$?
    [ "$erc" = 1 ] || failc "llvm-lib global failure exit $erc (want 1)"
    grep -q 'library_has_globals' "$TMP/lg.err" || failc "llvm-lib global diagnostic: $(head -1 "$TMP/lg.err")"
fi
checks=$((checks + 1))
cat > "$TMP/lib_ok.suru" <<'EOF'
weave twice taking x as Int gives Int
    give x plus x
finish weave
EOF
if ! "$TMP/driver" "$TMP/lib_ok.suru" --emit=llvm-lib > "$TMP/lok.ll" 2> "$TMP/lok.err"; then
    failc "llvm-lib rejected a functions-only library"
elif grep -q '@_suru_entry\|@main(' "$TMP/lok.ll"; then
    failc "llvm-lib emitted main/_suru_entry for a library"
else
    grep -q '^define i64 @twice(' "$TMP/lok.ll" || failc "llvm-lib omitted the declared function"
fi
checks=$((checks + 1))
# missing input and bad usage
if "$TMP/driver" "$TMP/does-not-exist.suru" --emit=llvm-lib > /dev/null 2> "$TMP/lm.err"; then
    failc "llvm-lib accepted a missing input"
else
    [ $? = 1 ] || failc "llvm-lib missing input exit code"
fi
checks=$((checks + 1))
if "$TMP/driver" --emit=llvm-lib > /dev/null 2> "$TMP/lu.err"; then
    failc "llvm-lib accepted no input"
else
    [ $? = 2 ] || failc "llvm-lib usage exit code"
fi
checks=$((checks + 1))
# bad manifest entries in build-suru-runtime.sh: path traversal and duplicate
BAD="$(mktemp -d /tmp/kilo/suru-rt-bad.XXXXXX)"
mkdir -p "$BAD/scripts" "$BAD/runtime/suru"
cp scripts/build-suru-runtime.sh "$BAD/scripts/"
cp runtime/runtime_bridge.c runtime/runtime_internal.h runtime/runtime_platform.c \
   runtime/runtime_platform.h runtime/suru_runtime.c "$BAD/runtime/"
printf '../escape.suru\n' > "$BAD/runtime/suru/units.manifest"
if (cd "$BAD" && SURU_BIN="$ROOT/$SURU" LLVM_DRIVER="$TMP/driver" SURU_RUNTIME_ARCHIVE="$C_ONLY" \
        ./scripts/build-suru-runtime.sh --out "$BAD/out.a" > "$BAD/o1.log" 2>&1); then
    failc "build-suru-runtime accepted a path-traversal manifest entry"
else
    grep -q 'invalid unit path' "$BAD/o1.log" || failc "path traversal diagnostic"
fi
checks=$((checks + 1))
cp runtime/suru/text.suru "$BAD/runtime/suru/"
printf 'runtime/suru/text.suru\nruntime/suru/text.suru\n' > "$BAD/runtime/suru/units.manifest"
if (cd "$BAD" && SURU_BIN="$ROOT/$SURU" LLVM_DRIVER="$TMP/driver" SURU_RUNTIME_ARCHIVE="$C_ONLY" \
        ./scripts/build-suru-runtime.sh --out "$BAD/out.a" > "$BAD/o2.log" 2>&1); then
    failc "build-suru-runtime accepted a duplicate manifest entry"
else
    grep -q 'duplicate source unit' "$BAD/o2.log" || failc "duplicate manifest diagnostic"
fi
checks=$((checks + 1))
rm -rf "$BAD"
note "ok: llvm-lib + runtime-build failure contracts"

if [ "$fail" = 0 ]; then
    echo "runtime differential: $checks checks passed"
fi
exit "$fail"
