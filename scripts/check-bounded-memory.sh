#!/bin/sh
# SURU 0.16 bounded-memory vertical slice test harness.
set -eu
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"
TMP="$(mktemp -d /tmp/kilo/suru-bounded.XXXXXX)"
trap 'rm -rf "$TMP"' EXIT
SURU_BIN="${SURU_BIN:-$ROOT/build/compiler/suru}"
PROGS=tests/bounded/programs

# 1. Build and run successful vertical slice with allocation instrumentation.
out=$("$SURU_BIN" build "$PROGS/list_slice.suru" --bounded -o "$TMP/list_slice")
[ "$out" = "$TMP/list_slice" ]
SURU_BOUNDED_WRAP_ALLOC=1 "$SURU_BIN" build "$PROGS/list_slice.suru" --bounded -o "$TMP/list_slice_alloc"
if ! nm "$TMP/list_slice_alloc" | grep -q "__wrap_malloc"; then
    echo "FAIL: allocation wrappers not linked into bounded executable"; exit 1
fi
"$TMP/list_slice_alloc" > "$TMP/slice.out" 2> "$TMP/slice.err"
printf '4\n4\n10\n5\n1\n' > "$TMP/slice.want"
cmp "$TMP/slice.out" "$TMP/slice.want"

# 2. Capacity exhaustion: exact-capacity append succeeds, +1 fails cleanly;
# existing elements/length remain observable before failure.
SURU_BOUNDED_WRAP_ALLOC=1 "$SURU_BIN" build "$PROGS/list_capacity.suru" --bounded -o "$TMP/list_capacity"
set +e
"$TMP/list_capacity" > "$TMP/cap.out" 2> "$TMP/cap.err"
cap_rc=$?
set -e
[ "$cap_rc" -eq 1 ] || { echo "FAIL: capacity exit $cap_rc"; cat "$TMP/cap.err"; exit 1; }
printf '8\n8\n' > "$TMP/cap.want"
cmp "$TMP/cap.out" "$TMP/cap.want"
grep -q "fixed-capacity collection exhausted" "$TMP/cap.err"

# 3. Bounds rejection on invalid indexing.
SURU_BOUNDED_WRAP_ALLOC=1 "$SURU_BIN" build "$PROGS/list_bounds.suru" --bounded -o "$TMP/list_bounds"
set +e
"$TMP/list_bounds" > "$TMP/bounds.out" 2> "$TMP/bounds.err"
bounds_rc=$?
set -e
[ "$bounds_rc" -eq 1 ] || { echo "FAIL: bounds exit $bounds_rc"; cat "$TMP/bounds.err"; exit 1; }
grep -q "collection index out of range" "$TMP/bounds.err"

# 4. Compile-time escape/unsupported rejections.
set +e
"$SURU_BIN" build "$PROGS/escape_return.suru" --bounded -o "$TMP/escape" > "$TMP/esc.out" 2>&1
esc_rc=$?
"$SURU_BIN" build "$PROGS/list_slice.suru" --bounded --bounded-stack-limit=16 -o "$TMP/stack" > "$TMP/stack.out" 2>&1
stack_rc=$?
"$SURU_BIN" build "$PROGS/unsupported_text.suru" --bounded -o "$TMP/text" > "$TMP/text.out" 2>&1
text_rc=$?
set -e
[ "$esc_rc" -ne 0 ] && grep -q "storage-escape" "$TMP/esc.out"
[ "$stack_rc" -ne 0 ] && grep -q "stack-limit-exceeded" "$TMP/stack.out"
[ "$text_rc" -ne 0 ] && grep -q "bounded-unsupported" "$TMP/text.out"

# 5. Bounded archive must not reference general-purpose allocation symbols.
if nm -u "$ROOT/build/runtime/libsuru-bounded-runtime.a" 2>/dev/null | grep -qE ' U (malloc|calloc|realloc|free)$'; then
    echo "FAIL: bounded runtime archive references heap allocation"
    exit 1
fi
# 6. Legacy runtime symbols must not be linked into the strict bounded binary.
if nm "$TMP/list_slice_alloc" 2>/dev/null | grep -qE 'suru_runtime_init|suru_runtime_shutdown|suru_list_int$|suru_list_append_int|suru_retain$|suru_release$'; then
    echo "FAIL: legacy runtime symbols present in bounded executable"
    exit 1
fi

# 7. SURU-written LLVM backend bounded mode: emit, verify, link bounded-only,
# run under allocation wrappers, compare with C backend output.
DRIVER="${SELFHOST_DRIVER:-}"
if [ -z "$DRIVER" ]; then
    DRIVER="$TMP/selfhost-driver"
    SURU_BIN="$SURU_BIN" \
    SURU_RUNTIME_ARCHIVE="${SURU_RUNTIME_ARCHIVE:-$ROOT/build/runtime/libsuru-runtime.a}" \
    MANIFEST=compiler/selfhost/units.driver.manifest \
        ./scripts/build-selfhost.sh "$DRIVER" > "$TMP/selfhost-build.log" 2>&1 || {
            echo "FAIL: selfhost driver build for bounded mode"; cat "$TMP/selfhost-build.log"; exit 1;
        }
fi
"$DRIVER" "$PROGS/list_slice.suru" --emit=llvm --bounded > "$TMP/suru_slice.ll" 2> "$TMP/suru_slice.err"
/usr/lib/llvm-21/bin/opt -passes=verify -disable-output "$TMP/suru_slice.ll"
/usr/lib/llvm-21/bin/llc -relocation-model=pic -filetype=obj "$TMP/suru_slice.ll" -o "$TMP/suru_slice.o"
cc "$TMP/suru_slice.o" "$ROOT/build/runtime/libsuru-bounded-runtime.a" -o "$TMP/suru_slice" \
    -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc,--wrap=free \
    -Wl,-u,__wrap_malloc -Wl,-u,__wrap_calloc -Wl,-u,__wrap_realloc -Wl,-u,__wrap_free
"$TMP/suru_slice" > "$TMP/suru_slice.out" 2> "$TMP/suru_slice_runtime.err"
cmp "$TMP/suru_slice.out" "$TMP/slice.want"
if nm "$TMP/suru_slice" 2>/dev/null | grep -qE 'suru_runtime_init|suru_runtime_shutdown|suru_list_int$|suru_list_append_int|suru_retain$|suru_release$'; then
    echo "FAIL: legacy runtime symbols present in SURU bounded executable"; exit 1
fi
# Runtime capacity failure through SURU backend.
"$DRIVER" "$PROGS/list_capacity.suru" --emit=llvm --bounded > "$TMP/suru_cap.ll"
/usr/lib/llvm-21/bin/llc -relocation-model=pic -filetype=obj "$TMP/suru_cap.ll" -o "$TMP/suru_cap.o"
cc "$TMP/suru_cap.o" "$ROOT/build/runtime/libsuru-bounded-runtime.a" -o "$TMP/suru_cap"
set +e
"$TMP/suru_cap" > "$TMP/suru_cap.out" 2> "$TMP/suru_cap.err"
scap_rc=$?
set -e
[ "$scap_rc" -eq 1 ] && cmp "$TMP/suru_cap.out" "$TMP/cap.want"
grep -q "fixed-capacity collection exhausted" "$TMP/suru_cap.err"
# Compile-time rejections through SURU backend (stage protocol: exit 3 verify_failure).
set +e
"$DRIVER" "$PROGS/escape_return.suru" --emit=llvm --bounded > "$TMP/se.out" 2> "$TMP/se.err"
se_rc=$?
"$DRIVER" "$PROGS/unsupported_text.suru" --emit=llvm --bounded > "$TMP/st.out" 2> "$TMP/st.err"
st_rc=$?
"$DRIVER" tests/selfhost/sir_valid/hello.sir --emit=llvm --bounded > "$TMP/ss.out" 2> "$TMP/ss.err"
ss_rc=$?
set -e
[ "$se_rc" -eq 3 ] && grep -q '^verify_failure$' "$TMP/se.err"
[ "$st_rc" -eq 3 ] && grep -q '^verify_failure$' "$TMP/st.err"
[ "$ss_rc" -eq 2 ] && grep -q 'bounded mode requires .suru source' "$TMP/ss.err"

# 8. Verifier allocation-failure hardening: C ownership/bounded verifier must
# fail closed (verification-oom, never accept/crash) at injected points.
n=0
while [ "$n" -le 10 ]; do
    set +e
    SURU_VERIFY_FAIL_ALLOC_AFTER="$n" "$SURU_BIN" build "$PROGS/list_slice.suru" \
        --bounded -o "$TMP/oom_$n" > "$TMP/oom.out" 2>&1
    oom_rc=$?
    set -e
    if [ "$oom_rc" -eq 0 ] || [ "$oom_rc" -ge 128 ]; then
        echo "FAIL: C verifier allocation failure $n rc=$oom_rc"; cat "$TMP/oom.out"; exit 1
    fi
    grep -q "verification-oom" "$TMP/oom.out"
    n=$((n + 1))
done

# 9. SURU verifier allocation failure: structured verification-oom failure,
# non-zero and no output accepted.
set +e
SURU_VERIFIER_MODE=1 SURU_TEST_ALLOC_FAIL_AFTER=0 "$DRIVER" "$PROGS/list_slice.suru" \
    --emit=llvm --bounded > "$TMP/soom.ll" 2> "$TMP/soom.err"
soom_rc=$?
set -e
[ "$soom_rc" -ne 0 ] && [ "$soom_rc" -lt 128 ] && [ ! -s "$TMP/soom.ll" ]
grep -q "verification-oom" "$TMP/soom.err"

# 10. 0.16 Bool lists: C and SURU backend success, capacity failure, allocation
# wrappers and legacy-symbol audits.
SURU_BOUNDED_WRAP_ALLOC=1 "$SURU_BIN" build "$PROGS/list_bool_slice.suru" \
    --bounded -o "$TMP/lb_alloc"
printf '3\ntrue\ntrue\ntrue\nfalse\n' > "$TMP/lb.want"
"$TMP/lb_alloc" > "$TMP/lb.out" 2> "$TMP/lb.err"
cmp "$TMP/lb.out" "$TMP/lb.want"
if nm "$TMP/lb_alloc" | grep -qE 'suru_runtime_|suru_list_|suru_retain$|suru_release$'; then
    echo "FAIL: legacy runtime symbol in C bounded Bool executable"; exit 1
fi
SURU_BOUNDED_WRAP_ALLOC=1 "$SURU_BIN" build "$PROGS/list_bool_capacity.suru" \
    --bounded -o "$TMP/lb_cap"
set +e
"$TMP/lb_cap" > "$TMP/lb_cap.out" 2> "$TMP/lb_cap.err"
lbcap_rc=$?
set -e
[ "$lbcap_rc" -eq 1 ]
printf 'false\n8\n' > "$TMP/lbcap.want"
cmp "$TMP/lb_cap.out" "$TMP/lbcap.want"
grep -q "fixed-capacity collection exhausted" "$TMP/lb_cap.err"

"$DRIVER" "$PROGS/list_bool_slice.suru" --emit=llvm --bounded > "$TMP/slb.ll"
/usr/lib/llvm-21/bin/opt -passes=verify -disable-output "$TMP/slb.ll"
/usr/lib/llvm-21/bin/llc -relocation-model=pic -filetype=obj "$TMP/slb.ll" -o "$TMP/slb.o"
cc "$TMP/slb.o" "$ROOT/build/runtime/libsuru-bounded-runtime.a" -o "$TMP/slb" \
    -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc,--wrap=free \
    -Wl,-u,__wrap_malloc -Wl,-u,__wrap_calloc -Wl,-u,__wrap_realloc -Wl,-u,__wrap_free
"$TMP/slb" > "$TMP/slb.out" 2> "$TMP/slb.err"
cmp "$TMP/slb.out" "$TMP/lb.want"
if nm "$TMP/slb" | grep -qE 'suru_runtime_|suru_list_bool|suru_list_|suru_retain$|suru_release$'; then
    echo "FAIL: legacy runtime symbol in SURU bounded Bool executable"; exit 1
fi

# 11. 0.16 bounded global scalar storage: Int/Bool init, hold/vary, function
# mutation/access, C/SURU parity, allocation wrappers, legacy-symbol audit.
SURU_BOUNDED_WRAP_ALLOC=1 "$SURU_BIN" build "$PROGS/globals_scalars.suru" \
    --bounded -o "$TMP/glob_alloc"
printf '5\ntrue\n5\nfalse\n5\nfalse\n5\n' > "$TMP/glob.want"
"$TMP/glob_alloc" > "$TMP/glob.out" 2> "$TMP/glob.err"
cmp "$TMP/glob.out" "$TMP/glob.want"
if nm "$TMP/glob_alloc" | grep -qE 'suru_runtime_|suru_global_uninitialized|suru_list_|suru_retain$|suru_release$'; then
    echo "FAIL: legacy runtime symbol in C bounded global executable"; exit 1
fi
"$DRIVER" "$PROGS/globals_scalars.suru" --emit=llvm --bounded > "$TMP/sglob.ll"
/usr/lib/llvm-21/bin/opt -passes=verify -disable-output "$TMP/sglob.ll"
/usr/lib/llvm-21/bin/llc -relocation-model=pic -filetype=obj "$TMP/sglob.ll" -o "$TMP/sglob.o"
cc "$TMP/sglob.o" "$ROOT/build/runtime/libsuru-bounded-runtime.a" -o "$TMP/sglob" \
    -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc,--wrap=free \
    -Wl,-u,__wrap_malloc -Wl,-u,__wrap_calloc -Wl,-u,__wrap_realloc -Wl,-u,__wrap_free
"$TMP/sglob" > "$TMP/sglob.out" 2> "$TMP/sglob.err"
cmp "$TMP/sglob.out" "$TMP/glob.want"
if nm "$TMP/sglob" | grep -qE 'suru_runtime_|suru_global_uninitialized|suru_list_|suru_retain$|suru_release$'; then
    echo "FAIL: legacy runtime symbol in SURU bounded global executable"; exit 1
fi

# 12. C/SURU rejection class parity on escape/unsupported/global ordering/ref
# globals (C detailed class vs SURU structured diagnostics).
check_reject_parity() {
    f="$1"; cls="$2"
    set +e
    "$SURU_BIN" build "$f" --bounded -o "$TMP/rej" > "$TMP/rej_c.out" 2> "$TMP/rej_c.err"
    rc_c=$?
    "$DRIVER" "$f" --emit=llvm --bounded --diagnostics=structured > "$TMP/rej_s.out" 2> "$TMP/rej_s.err"
    rc_s=$?
    set -e
    [ "$rc_c" -ne 0 ] && grep -q "$cls" "$TMP/rej_c.err"
    [ "$rc_s" -eq 3 ] && grep -q "verify_failure class=$cls" "$TMP/rej_s.err"
}
check_reject_parity "$PROGS/escape_return.suru" "storage-escape"
check_reject_parity "$PROGS/unsupported_text.suru" "bounded-unsupported"
check_reject_parity "$PROGS/global_order_bad.suru" "storage-order-violation"
check_reject_parity "$PROGS/global_ref_unsupported.suru" "bounded-unsupported"

# 13. Stack limit configuration consistency: exact limit accepted both,
# limit-1 rejected both, invalid values rejected both; no C-only env path.
"$SURU_BIN" build "$PROGS/list_slice.suru" --bounded --bounded-stack-limit=160 \
    -o "$TMP/sl160"
[ "$("$TMP/sl160")" = "$(printf '4\n4\n10\n5\n1')" ]
"$DRIVER" "$PROGS/list_slice.suru" --emit=llvm --bounded --bounded-stack-limit=160 > "$TMP/sl160.ll"
/usr/lib/llvm-21/bin/opt -passes=verify -disable-output "$TMP/sl160.ll"
set +e
"$SURU_BIN" build "$PROGS/list_slice.suru" --bounded --bounded-stack-limit=159 \
    -o "$TMP/sl159" > "$TMP/sl159c.out" 2>&1
rc_sl_c=$?
"$DRIVER" "$PROGS/list_slice.suru" --emit=llvm --bounded --bounded-stack-limit=159 \
    --diagnostics=structured > "$TMP/sl159s.out" 2> "$TMP/sl159s.err"
rc_sl_s=$?
"$SURU_BIN" build "$PROGS/list_slice.suru" --bounded --bounded-stack-limit=0 \
    -o "$TMP/sl0" > "$TMP/sl0c.out" 2>&1
rc_inv_c=$?
"$DRIVER" "$PROGS/list_slice.suru" --emit=llvm --bounded --bounded-stack-limit=abc \
    > "$TMP/slbad.out" 2> "$TMP/slbad.err"
rc_inv_s=$?
set -e
[ "$rc_sl_c" -ne 0 ] && grep -q "stack-limit-exceeded" "$TMP/sl159c.out"
[ "$rc_sl_s" -eq 3 ] && grep -q "verify_failure class=stack-limit-exceeded" "$TMP/sl159s.err"
[ "$rc_inv_c" -ne 0 ] && grep -q "invalid-stack-limit" "$TMP/sl0c.out"
[ "$rc_inv_s" -eq 2 ] && grep -q "invalid-stack-limit" "$TMP/slbad.err"

echo "bounded_programs: Int/Bool lists, globals, capacity, bounds, rejection parity, allocation audit, stack limits, verifier OOM OK"
