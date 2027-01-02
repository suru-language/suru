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
"$SURU_BIN" build "$PROGS/text_list_global.suru" --bounded -o "$TMP/text" > "$TMP/text.out" 2>&1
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
"$DRIVER" "$PROGS/text_list_global.suru" --emit=llvm --bounded > "$TMP/st.out" 2> "$TMP/st.err"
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

# 8b. Same allocation-failure hardening over a bounded Text verifier path.
n=0
while [ "$n" -le 12 ]; do
    set +e
    SURU_VERIFY_FAIL_ALLOC_AFTER="$n" "$SURU_BIN" build "$PROGS/text_join_chain.suru" \
        --bounded -o "$TMP/toom_$n" > "$TMP/toom.out" 2>&1
    toom_rc=$?
    set -e
    if [ "$toom_rc" -eq 0 ] || [ "$toom_rc" -ge 128 ]; then
        echo "FAIL: C Text verifier allocation failure $n rc=$toom_rc"; cat "$TMP/toom.out"; exit 1
    fi
    grep -q "verification-oom" "$TMP/toom.out"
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

# 9b. SURU verifier allocation failure on a bounded Text program.
set +e
SURU_VERIFIER_MODE=1 SURU_TEST_ALLOC_FAIL_AFTER=0 "$DRIVER" "$PROGS/text_join_chain.suru" \
    --emit=llvm --bounded > "$TMP/soomt.ll" 2> "$TMP/soomt.err"
soomt_rc=$?
set -e
[ "$soomt_rc" -ne 0 ] && [ "$soomt_rc" -lt 128 ] && [ ! -s "$TMP/soomt.ll" ]
grep -q "verification-oom" "$TMP/soomt.err"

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
# 0.21 canonical structured diagnostic detail parity (C vs SURU): the full
# single-line detail must match exactly for the same fixture and source line.
check_diag_parity() {
    f="$1"
    set +e
    "$SURU_BIN" build "$f" --bounded --diagnostics=structured -o "$TMP/rej" \
        > "$TMP/diag_c.out" 2> "$TMP/diag_c.err"
    rc_c=$?
    "$DRIVER" "$f" --emit=llvm --bounded --diagnostics=structured \
        > "$TMP/diag_s.out" 2> "$TMP/diag_s.err"
    rc_s=$?
    set -e
    [ "$rc_c" -ne 0 ] && grep -q '^verify_failure ' "$TMP/diag_c.err"
    [ "$rc_s" -eq 3 ]
    c_line=$(grep -m1 '^verify_failure ' "$TMP/diag_c.err" || true)
    s_line=$(grep -m1 '^verify_failure ' "$TMP/diag_s.err" || true)
    [ -n "$c_line" ] && [ "$c_line" = "$s_line" ]
}
check_diag_parity "$PROGS/map_alias.suru"
check_diag_parity "$PROGS/map_sorted_keys_unknown.suru"
check_diag_parity "$PROGS/map_sorted_keys_param.suru"
check_diag_parity "$PROGS/text_list_return_mix.suru"
check_diag_parity "$PROGS/escape_return.suru"
check_diag_parity "$PROGS/map_alt_overflow.suru"
check_diag_parity "$PROGS/text_list_dynamic_origin.suru"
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

# 14. 0.17 bounded Text: literals, length, at/indexing, iteration + control
# flow, join, text_of, equality, local rebinding, immutable literal global,
# multi-step capacity inference; C/SURU output parity, allocation wrappers,
# no legacy Text/runtime symbols, runtime failure, compile-time rejection
# parity, stack-limit boundary parity, legacy-vs-bounded differential.
text_want() {
    case "$1" in
        text_literal) printf '\nHello\ncafé😀\nÀéîõü\na\na\n' ;;
        text_length) printf '0\n5\n5\n' ;;
        text_index) printf 'c\n😀\né\né\ne\n' ;;
        text_iterate) printf 'c\na\nf\né\n😀\n' ;;
        text_iterate_control) printf 'c\na\nc\n' ;;
        text_join) printf 'Hello World\nempty-a\nempty-b\n\ncafé😀\n' ;;
        text_of) printf '42\n-7\n9223372036854775807\n-9223372036854775808\ntrue\nfalse\n' ;;
        text_equal) printf 'true\nfalse\ntrue\ntrue\ntrue\nfalse\n' ;;
        text_rebind) printf 'one\ntwo\nprefix\n6\n' ;;
        text_global) printf 'global-lit\n10\ng\n' ;;
        text_join_chain) printf 'aabbcc\n6\n' ;;
        text_param) printf '3\n' ;;
        text_call_param_order) printf '3\n' ;;
        text_call_ret_order) printf 'lit\n' ;;
        text_return) printf 'lit\n' ;;
        text_view_escape) printf 'a\n' ;;
        text_param_multi) printf 'ab\ncafé\n6\n' ;;
        text_param_iterate) printf '4\n' ;;
        text_param_view_arg) printf 'e\n' ;;
        text_return_view_of_param) printf 'b\n' ;;
        text_return_view_nested) printf 'b\n' ;;
        text_return_branch) printf 'one\ntwo\n' ;;
        text_return_global_lit) printf 'global\n' ;;
        text_param_rebind) printf 'a\n' ;;
        text_cfg_branch_slot) printf '5\n' ;;
        text_loop_reassign) printf 'ab\n' ;;
        text_loop_view) printf 'w\n' ;;
        text_early_return) printf 'empty\nhi\n' ;;
        text_recursive_param) printf 'a\n' ;;
        text_branch_scope) printf 'a\n1\n7\nb\n2\n7\n' ;;
        unsupported_text) printf '1\n' ;;
        text_borrow_list) printf '1\n' ;;
        text_list_empty) printf '0\n' ;;
        text_list_literal) printf '4\na\ncafé\n\n😀\n' ;;
        text_list_global_elem) printf '2\nglob\nlit\n' ;;
        text_list_mutate) printf '4\nz\n3\nz\nc\ne\n' ;;
        text_list_iterate) printf 'a\ncafé\n😀\na\n😀\na\n' ;;
        text_list_eq) printf 'true\nfalse\ntrue\ntrue\nfalse\nfalse\ntrue\n' ;;
        text_list_local_elem) printf '3\nabcd\n42\n' ;;
        text_list_param_elem) printf '2\na\nabc\n' ;;
        text_list_cfg) printf '5\n7\n' ;;
        text_list_iter_call) printf '1\n4\n1\n' ;;
        text_list_capacity_exact) printf '8\nk\n' ;;
        text_list_exact_replace) printf 'zero\n' ;;
        text_list_exact_remove) printf 'ok\n' ;;
    esac
}
text_ok() {
    n="$1"
    f="$PROGS/$n.suru"
    text_want "$n" > "$TMP/$n.want"
    SURU_BOUNDED_WRAP_ALLOC=1 "$SURU_BIN" build "$f" --bounded -o "$TMP/$n.c" \
        > "$TMP/$n.cbuild" 2>&1 || { echo "FAIL: C build $n"; cat "$TMP/$n.cbuild"; exit 1; }
    "$TMP/$n.c" > "$TMP/$n.co" 2> "$TMP/$n.ce" || { echo "FAIL: C run $n"; cat "$TMP/$n.ce"; exit 1; }
    cmp "$TMP/$n.co" "$TMP/$n.want"
    if nm "$TMP/$n.c" 2>/dev/null | grep -qE 'suru_runtime_|suru_text_|suru_list_|suru_retain$|suru_release$'; then
        echo "FAIL: legacy runtime/Text symbol in C bounded Text $n"; exit 1
    fi
    "$DRIVER" "$f" --emit=llvm --bounded > "$TMP/$n.ll" 2> "$TMP/$n.se"
    /usr/lib/llvm-21/bin/opt -passes=verify -disable-output "$TMP/$n.ll"
    /usr/lib/llvm-21/bin/llc -relocation-model=pic -filetype=obj "$TMP/$n.ll" -o "$TMP/$n.o"
    cc "$TMP/$n.o" "$ROOT/build/runtime/libsuru-bounded-runtime.a" -o "$TMP/$n.s" \
        -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc,--wrap=free \
        -Wl,-u,__wrap_malloc -Wl,-u,__wrap_calloc -Wl,-u,__wrap_realloc -Wl,-u,__wrap_free
    "$TMP/$n.s" > "$TMP/$n.so" 2> "$TMP/$n.serr" || { echo "FAIL: SURU run $n"; cat "$TMP/$n.serr"; exit 1; }
    cmp "$TMP/$n.so" "$TMP/$n.want"
    if nm "$TMP/$n.s" 2>/dev/null | grep -qE 'suru_runtime_|suru_text_|suru_list_|suru_retain$|suru_release$'; then
        echo "FAIL: legacy runtime/Text symbol in SURU bounded Text $n"; exit 1
    fi
    "$SURU_BIN" build "$f" -o "$TMP/$n.l" > "$TMP/$n.lbuild" 2>&1 || {
        echo "FAIL: legacy build $n"; cat "$TMP/$n.lbuild"; exit 1; }
    "$TMP/$n.l" > "$TMP/$n.lo" 2> "$TMP/$n.le" || { echo "FAIL: legacy run $n"; cat "$TMP/$n.le"; exit 1; }
    cmp "$TMP/$n.lo" "$TMP/$n.want"
    # -O1 must keep accepting and behaving identically on both pipelines.
    SURU_BOUNDED_WRAP_ALLOC=1 "$SURU_BIN" build "$f" --bounded -O1 -o "$TMP/$n.c1" \
        > "$TMP/$n.c1build" 2>&1 || { echo "FAIL: C -O1 build $n"; cat "$TMP/$n.c1build"; exit 1; }
    "$TMP/$n.c1" > "$TMP/$n.c1o" 2> "$TMP/$n.c1e" || { echo "FAIL: C -O1 run $n"; cat "$TMP/$n.c1e"; exit 1; }
    cmp "$TMP/$n.c1o" "$TMP/$n.want"
    "$DRIVER" "$f" --emit=llvm --bounded -O1 > "$TMP/$n.o1.ll" 2> "$TMP/$n.o1.se"
    /usr/lib/llvm-21/bin/opt -passes=verify -disable-output "$TMP/$n.o1.ll"
    /usr/lib/llvm-21/bin/llc -relocation-model=pic -filetype=obj "$TMP/$n.o1.ll" -o "$TMP/$n.o1.o"
    cc "$TMP/$n.o1.o" "$ROOT/build/runtime/libsuru-bounded-runtime.a" -o "$TMP/$n.o1.s" \
        -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc,--wrap=free \
        -Wl,-u,__wrap_malloc -Wl,-u,__wrap_calloc -Wl,-u,__wrap_realloc -Wl,-u,__wrap_free
    "$TMP/$n.o1.s" > "$TMP/$n.o1.so" 2> "$TMP/$n.o1.serr" || { echo "FAIL: SURU -O1 run $n"; cat "$TMP/$n.o1.serr"; exit 1; }
    cmp "$TMP/$n.o1.so" "$TMP/$n.want"
}
for n in text_literal text_length text_index text_iterate text_iterate_control \
         text_join text_of text_equal text_rebind text_global text_join_chain \
         text_param text_call_param_order text_call_ret_order text_return \
         text_view_escape; do
    text_ok "$n"
done
# Static literal dedup: repeated text{a} shares one string constant/descriptor.
[ "$(grep -c 'c"a\\00"' "$TMP/text_literal.ll")" -eq 1 ]
# Deterministic emit: two runs produce byte-identical LLVM IR.
"$DRIVER" "$PROGS/text_literal.suru" --emit=llvm --bounded > "$TMP/lit2.ll"
cmp "$TMP/text_literal.ll" "$TMP/lit2.ll"

# Runtime failure: scalar indexing past the end is a bounded runtime error.
SURU_BOUNDED_WRAP_ALLOC=1 "$SURU_BIN" build "$PROGS/text_index_bad.suru" \
    --bounded -o "$TMP/tib_c"
set +e
"$TMP/tib_c" > "$TMP/tib_c.out" 2> "$TMP/tib_c.err"
tib_c_rc=$?
set -e
[ "$tib_c_rc" -eq 1 ] && [ ! -s "$TMP/tib_c.out" ]
grep -q "text index out of range" "$TMP/tib_c.err"
"$DRIVER" "$PROGS/text_index_bad.suru" --emit=llvm --bounded > "$TMP/tib.ll"
/usr/lib/llvm-21/bin/llc -relocation-model=pic -filetype=obj "$TMP/tib.ll" -o "$TMP/tib.o"
cc "$TMP/tib.o" "$ROOT/build/runtime/libsuru-bounded-runtime.a" -o "$TMP/tib_s" \
    -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc,--wrap=free \
    -Wl,-u,__wrap_malloc -Wl,-u,__wrap_calloc -Wl,-u,__wrap_realloc -Wl,-u,__wrap_free
set +e
"$TMP/tib_s" > "$TMP/tib_s.out" 2> "$TMP/tib_s.err"
tib_s_rc=$?
set -e
[ "$tib_s_rc" -eq 1 ] && [ ! -s "$TMP/tib_s.out" ]
grep -q "text index out of range" "$TMP/tib_s.err"

# Compile-time Text rejection parity (C detailed class vs SURU structured).
check_reject_parity "$PROGS/text_iter_escape.suru" "storage-escape"
check_reject_parity "$PROGS/text_join_growth.suru" "text-capacity-unknown"

# Bounded Text stack-limit boundaries agree C/SURU (exact limit accepted,
# limit-1 rejected with stack-limit-exceeded).
for spec in "text_join_chain 90 89" "text_join 234 233" "text_return 40 39" "text_list_empty 336 335" "text_list_literal 496 495" "text_list_mutate 496 495"; do
    set -- $spec
    tn="$1"; ok="$2"; bad="$3"
    "$SURU_BIN" build "$PROGS/$tn.suru" --bounded --bounded-stack-limit=$ok \
        -o "$TMP/$tn.ok" > "$TMP/$tn.okc" 2>&1 || { echo "FAIL: $tn limit $ok C"; cat "$TMP/$tn.okc"; exit 1; }
    "$DRIVER" "$PROGS/$tn.suru" --emit=llvm --bounded --bounded-stack-limit=$ok \
        > "$TMP/$tn.ok.ll" 2> "$TMP/$tn.ok.se"
    set +e
    "$SURU_BIN" build "$PROGS/$tn.suru" --bounded --bounded-stack-limit=$bad \
        -o "$TMP/$tn.bad" > "$TMP/$tn.badc" 2>&1
    rc_bad_c=$?
    "$DRIVER" "$PROGS/$tn.suru" --emit=llvm --bounded --bounded-stack-limit=$bad \
        --diagnostics=structured > /dev/null 2> "$TMP/$tn.bad.se"
    rc_bad_s=$?
    set -e
    [ "$rc_bad_c" -ne 0 ] && grep -q "stack-limit-exceeded" "$TMP/$tn.badc"
    [ "$rc_bad_s" -eq 3 ] && grep -q "verify_failure class=stack-limit-exceeded" "$TMP/$tn.bad.se"
done

# C-only valid-literal check: invalid UTF-8 bytes in a literal are rejected by
# the C bounded verifier (the SURU lexer rejects non-UTF-8 source earlier).
printf 'show text{a\377b}\n' > "$TMP/badutf8.suru"
set +e
"$SURU_BIN" build "$TMP/badutf8.suru" --bounded -o "$TMP/bu_c" > "$TMP/bu.out" 2>&1
bu_rc=$?
set -e
[ "$bu_rc" -ne 0 ] && grep -q "invalid-utf8-literal" "$TMP/bu.out"

# 15. 0.18 interprocedural bounded Text: borrowed params, verified returns,
# CFG provenance, summaries/recursion, module-qualified calls, invalid local
# returns and recursive-unknown rejection; C/SURU parity at -O0/-O1, legacy
# differential for valid cases, allocation wrappers and nm audits.
for n in text_param_multi text_param_iterate text_param_view_arg \
         text_return_view_of_param text_return_view_nested text_return_branch \
         text_return_global_lit text_param_rebind text_cfg_branch_slot \
         text_loop_reassign text_loop_view text_early_return text_recursive_param \
         text_branch_scope; do
    text_ok "$n"
done
check_reject_parity "$PROGS/text_return_local_join.suru" "text-return-local"
check_reject_parity "$PROGS/text_return_local_of.suru" "text-return-local"
check_reject_parity "$PROGS/text_return_view_of_local.suru" "text-return-local"
check_reject_parity "$PROGS/text_call_local_escape.suru" "text-return-local"
check_reject_parity "$PROGS/text_join_param.suru" "text-capacity-unknown"
check_reject_parity "$PROGS/text_recursive_unbounded.suru" "text-recursive-summary-unknown"
check_reject_parity "$PROGS/text_param_charcode.suru" "text-borrow-invalid"

# Cross-module bounded Text call (directory-relative real module loader).
MODS="$ROOT/tests/bounded/modules"
printf 'm\n6\n' > "$TMP/text_module_call.want"
SURU_BOUNDED_WRAP_ALLOC=1 "$SURU_BIN" build "$MODS/text_module_call.suru" --bounded \
    -o "$TMP/text_module_call.c" > "$TMP/tmc.cbuild" 2>&1 || {
    echo "FAIL: C build text_module_call"; cat "$TMP/tmc.cbuild"; exit 1; }
"$TMP/text_module_call.c" > "$TMP/tmc.co" 2> "$TMP/tmc.ce" || {
    echo "FAIL: C run text_module_call"; cat "$TMP/tmc.ce"; exit 1; }
cmp "$TMP/tmc.co" "$TMP/text_module_call.want"
if nm "$TMP/text_module_call.c" 2>/dev/null | grep -qE 'suru_runtime_|suru_text_|suru_list_|suru_retain$|suru_release$'; then
    echo "FAIL: legacy symbol in C text_module_call"; exit 1
fi
"$SURU_BIN" build "$MODS/text_module_call.suru" -o "$TMP/tmc.l" > "$TMP/tmc.lbuild" 2>&1 || {
    echo "FAIL: legacy build text_module_call"; cat "$TMP/tmc.lbuild"; exit 1; }
"$TMP/tmc.l" > "$TMP/tmc.lo" 2> /dev/null
cmp "$TMP/tmc.lo" "$TMP/text_module_call.want"
"$DRIVER" "$MODS/text_module_call.suru" --emit=llvm --bounded > "$TMP/tmc.ll" 2> "$TMP/tmc.se"
/usr/lib/llvm-21/bin/opt -passes=verify -disable-output "$TMP/tmc.ll"
/usr/lib/llvm-21/bin/llc -relocation-model=pic -filetype=obj "$TMP/tmc.ll" -o "$TMP/tmc.o"
cc "$TMP/tmc.o" "$ROOT/build/runtime/libsuru-bounded-runtime.a" -o "$TMP/tmc.s" \
    -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc,--wrap=free \
    -Wl,-u,__wrap_malloc -Wl,-u,__wrap_calloc -Wl,-u,__wrap_realloc -Wl,-u,__wrap_free
"$TMP/tmc.s" > "$TMP/tmc.so" 2> "$TMP/tmc.serr" || {
    echo "FAIL: SURU run text_module_call"; cat "$TMP/tmc.serr"; exit 1; }
cmp "$TMP/tmc.so" "$TMP/text_module_call.want"
if nm "$TMP/tmc.s" 2>/dev/null | grep -qE 'suru_runtime_|suru_text_|suru_list_|suru_retain$|suru_release$'; then
    echo "FAIL: legacy symbol in SURU text_module_call"; exit 1
fi

# Verifier OOM fail-closed on the interprocedural Text path (CFG/summaries).
set +e
SURU_VERIFY_FAIL_ALLOC_AFTER=0 "$SURU_BIN" build "$PROGS/text_param_multi.suru" \
    --bounded -o "$TMP/tpm_oom" > "$TMP/tpm_oom.out" 2>&1
tpm_oom_rc=$?
set -e
[ "$tpm_oom_rc" -ne 0 ] && [ "$tpm_oom_rc" -lt 128 ]
grep -q "verification-oom" "$TMP/tpm_oom.out"
set +e
SURU_VERIFIER_MODE=1 SURU_TEST_ALLOC_FAIL_AFTER=0 "$DRIVER" "$PROGS/text_param_multi.suru" \
    --emit=llvm --bounded > "$TMP/tpm_soom.ll" 2> "$TMP/tpm_soom.err"
tpm_soom_rc=$?
set -e
[ "$tpm_soom_rc" -ne 0 ] && [ "$tpm_soom_rc" -lt 128 ] && [ ! -s "$TMP/tpm_soom.ll" ]
grep -q "verification-oom" "$TMP/tpm_soom.err"

# 16. 0.19 bounded List of Text: inline descriptor storage, typed empty list,
# length/index/append/replace/remove/iteration/equality, static/global/param/
# local-stack elements, CFG element-origin unions, legacy differential,
# invalid element lifetime/escape/copy/signature/collection rejections,
# runtime index/capacity failures, exact frame boundaries and verifier OOM.
for n in text_list_empty text_list_literal text_list_global_elem \
         text_list_mutate text_list_iterate text_list_eq \
         text_list_local_elem text_list_param_elem text_list_cfg \
         text_list_iter_call text_list_capacity_exact \
         text_list_exact_replace text_list_exact_remove \
         unsupported_text text_borrow_list; do
    text_ok "$n"
done
check_reject_parity "$PROGS/text_list_iter_escape.suru" "storage-escape"
check_reject_parity "$PROGS/text_list_return_local.suru" "text-return-local"
check_reject_parity "$PROGS/text_list_return_mix.suru" "text-return-local"
check_reject_parity "$PROGS/text_list_dynamic_origin.suru" "text-return-local"
check_reject_parity "$PROGS/text_list_return_type.suru" "storage-escape"
check_reject_parity "$PROGS/text_list_param.suru" "bounded-unsupported"
check_reject_parity "$PROGS/text_list_global.suru" "bounded-unsupported"
check_reject_parity "$PROGS/text_list_nested.suru" "bounded-unsupported"
check_reject_parity "$PROGS/text_list_alias.suru" "storage-escape"
check_reject_parity "$PROGS/text_list_local_loop.suru" "storage-escape"

# Runtime failures: bounds and capacity exhaustion preserve empty stdout and
# report identical deterministic messages on both pipelines.
for spec in "text_list_index_bad|collection index out of range" "text_list_capacity_bad|fixed-capacity collection exhausted"; do
    tn="${spec%%|*}"
    msg="${spec#*|}"
    SURU_BOUNDED_WRAP_ALLOC=1 "$SURU_BIN" build "$PROGS/$tn.suru" --bounded -o "$TMP/$tn.c" > "$TMP/$tn.cbuild" 2>&1
    set +e
    "$TMP/$tn.c" > "$TMP/$tn.co" 2> "$TMP/$tn.ce"
    rc_c=$?
    set -e
    [ "$rc_c" -eq 1 ] && [ ! -s "$TMP/$tn.co" ]
    grep -q "$msg" "$TMP/$tn.ce"
    "$DRIVER" "$PROGS/$tn.suru" --emit=llvm --bounded > "$TMP/$tn.ll" 2> "$TMP/$tn.se"
    /usr/lib/llvm-21/bin/opt -passes=verify -disable-output "$TMP/$tn.ll"
    /usr/lib/llvm-21/bin/llc -relocation-model=pic -filetype=obj "$TMP/$tn.ll" -o "$TMP/$tn.o"
    cc "$TMP/$tn.o" "$ROOT/build/runtime/libsuru-bounded-runtime.a" -o "$TMP/$tn.s" \
        -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc,--wrap=free \
        -Wl,-u,__wrap_malloc -Wl,-u,__wrap_calloc -Wl,-u,__wrap_realloc -Wl,-u,__wrap_free
    set +e
    "$TMP/$tn.s" > "$TMP/$tn.so" 2> "$TMP/$tn.serr"
    rc_s=$?
    set -e
    [ "$rc_s" -eq 1 ] && [ ! -s "$TMP/$tn.so" ]
    grep -q "$msg" "$TMP/$tn.serr"
done

# Verifier OOM fail-closed on the bounded List of Text path.
set +e
SURU_VERIFY_FAIL_ALLOC_AFTER=0 "$SURU_BIN" build "$PROGS/text_list_literal.suru" \
    --bounded -o "$TMP/tll_oom" > "$TMP/tll_oom.out" 2>&1
tll_oom_rc=$?
set -e
[ "$tll_oom_rc" -ne 0 ] && [ "$tll_oom_rc" -lt 128 ]
grep -q "verification-oom" "$TMP/tll_oom.out"
set +e
SURU_VERIFIER_MODE=1 SURU_TEST_ALLOC_FAIL_AFTER=0 "$DRIVER" "$PROGS/text_list_literal.suru" \
    --emit=llvm --bounded > "$TMP/tll_soom.ll" 2> "$TMP/tll_soom.err"
tll_soom_rc=$?
set -e
[ "$tll_soom_rc" -ne 0 ] && [ "$tll_soom_rc" -lt 128 ] && [ ! -s "$TMP/tll_soom.ll" ]
grep -q "verification-oom" "$TMP/tll_soom.err"

# 17. 0.20 bounded Maps and Sets of primitives: dense insertion-order storage,
# C and SURU backend parity, algebra/sorted, runtime failures (duplicate/missing
# map key), static/capacity/alias/iteration rejections, allocation audits.
ms_want() {
    case "$1" in
        map_literal) printf '3\n10\n30\ntrue\nfalse\n' ;;
        map_mutate) printf '0\n2\n21\n30\nfalse\n2\n3\n' ;;
        map_eq) printf 'true\nfalse\ntrue\ntrue\nfalse\n' ;;
        map_bool) printf '2\ntrue\nfalse\ntrue\ntrue\n1\n' ;;
        map_sorted_keys) printf '3\n1\n2\n3\n3\n20\n4\n4\n0\n3\n1\n2\n1\n7\n0\n10\n1\n10\n10\n' ;;
        branch_map_join) printf '1\n1\n' ;;
        set_literal) printf '3\ntrue\ntrue\ntrue\nfalse\n' ;;
        set_mutate) printf '3\n2\ntrue\nfalse\n1\n2\n' ;;
        set_algebra) printf '4\n3\n1\n2\n4\n1\n2\n2\n3\n1\nfalse\nfalse\n' ;;
        set_sorted) printf '5\n1\n2\n3\n4\n5\nfalse\ntrue\n' ;;
        set_eq) printf 'true\nfalse\ntrue\ntrue\nfalse\n' ;;
        set_bool) printf '2\ntrue\ntrue\ntrue\nfalse\n' ;;
        set_iter_mutate_after) printf '1\n2\n' ;;
    esac
}
ms_ok() {
    n="$1"
    f="$PROGS/$n.suru"
    ms_want "$n" > "$TMP/ms_$n.want"
    SURU_BOUNDED_WRAP_ALLOC=1 "$SURU_BIN" build "$f" --bounded -o "$TMP/ms_$n.c" \
        > "$TMP/ms_$n.cbuild" 2>&1 || { echo "FAIL: C build $n"; cat "$TMP/ms_$n.cbuild"; exit 1; }
    "$TMP/ms_$n.c" > "$TMP/ms_$n.co" 2> "$TMP/ms_$n.ce" || { echo "FAIL: C run $n"; cat "$TMP/ms_$n.ce"; exit 1; }
    cmp "$TMP/ms_$n.co" "$TMP/ms_$n.want"
    if nm "$TMP/ms_$n.c" 2>/dev/null | grep -qE 'suru_runtime_|suru_text_|suru_list_|suru_map_|suru_set_|suru_retain$|suru_release$'; then
        echo "FAIL: legacy runtime/collection symbol in C bounded Map/Set $n"; exit 1
    fi
    "$DRIVER" "$f" --emit=llvm --bounded > "$TMP/ms_$n.ll" 2> "$TMP/ms_$n.se"
    /usr/lib/llvm-21/bin/opt -passes=verify -disable-output "$TMP/ms_$n.ll"
    /usr/lib/llvm-21/bin/llc -relocation-model=pic -filetype=obj "$TMP/ms_$n.ll" -o "$TMP/ms_$n.o"
    cc "$TMP/ms_$n.o" "$ROOT/build/runtime/libsuru-bounded-runtime.a" -o "$TMP/ms_$n.s" \
        -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc,--wrap=free \
        -Wl,-u,__wrap_malloc -Wl,-u,__wrap_calloc -Wl,-u,__wrap_realloc -Wl,-u,__wrap_free
    "$TMP/ms_$n.s" > "$TMP/ms_$n.so" 2> "$TMP/ms_$n.serr" || { echo "FAIL: SURU run $n"; cat "$TMP/ms_$n.serr"; exit 1; }
    cmp "$TMP/ms_$n.so" "$TMP/ms_$n.want"
    if nm "$TMP/ms_$n.s" 2>/dev/null | grep -qE 'suru_runtime_|suru_text_|suru_list_|suru_map_|suru_set_|suru_retain$|suru_release$'; then
        echo "FAIL: legacy runtime/collection symbol in SURU bounded Map/Set $n"; exit 1
    fi
    "$SURU_BIN" build "$f" -o "$TMP/ms_$n.l" > "$TMP/ms_$n.lbuild" 2>&1 || {
        echo "FAIL: legacy build $n"; cat "$TMP/ms_$n.lbuild"; exit 1; }
    "$TMP/ms_$n.l" > "$TMP/ms_$n.lo" 2> "$TMP/ms_$n.le" || { echo "FAIL: legacy run $n"; cat "$TMP/ms_$n.le"; exit 1; }
    cmp "$TMP/ms_$n.lo" "$TMP/ms_$n.want"
    SURU_BOUNDED_WRAP_ALLOC=1 "$SURU_BIN" build "$f" --bounded -O1 -o "$TMP/ms_$n.c1" \
        > "$TMP/ms_$n.c1build" 2>&1 || { echo "FAIL: C -O1 build $n"; cat "$TMP/ms_$n.c1build"; exit 1; }
    "$TMP/ms_$n.c1" > "$TMP/ms_$n.c1o" 2> "$TMP/ms_$n.c1e" || { echo "FAIL: C -O1 run $n"; cat "$TMP/ms_$n.c1e"; exit 1; }
    cmp "$TMP/ms_$n.c1o" "$TMP/ms_$n.want"
    "$DRIVER" "$f" --emit=llvm --bounded -O1 > "$TMP/ms_$n.o1.ll" 2> "$TMP/ms_$n.o1.se"
    /usr/lib/llvm-21/bin/opt -passes=verify -disable-output "$TMP/ms_$n.o1.ll"
    /usr/lib/llvm-21/bin/llc -relocation-model=pic -filetype=obj "$TMP/ms_$n.o1.ll" -o "$TMP/ms_$n.o1.o"
    cc "$TMP/ms_$n.o1.o" "$ROOT/build/runtime/libsuru-bounded-runtime.a" -o "$TMP/ms_$n.o1.s" \
        -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc,--wrap=free \
        -Wl,-u,__wrap_malloc -Wl,-u,__wrap_calloc -Wl,-u,__wrap_realloc -Wl,-u,__wrap_free
    "$TMP/ms_$n.o1.s" > "$TMP/ms_$n.o1.so" 2> "$TMP/ms_$n.o1.serr" || { echo "FAIL: SURU -O1 run $n"; cat "$TMP/ms_$n.o1.serr"; exit 1; }
    cmp "$TMP/ms_$n.o1.so" "$TMP/ms_$n.want"
}
for n in map_literal map_mutate map_eq map_bool map_sorted_keys branch_map_join set_literal set_mutate \
         set_algebra set_sorted set_eq set_bool set_iter_mutate_after; do
    ms_ok "$n"
done
check_reject_parity "$PROGS/map_param.suru" "bounded-unsupported"
check_reject_parity "$PROGS/map_return.suru" "storage-escape"
check_reject_parity "$PROGS/map_global.suru" "bounded-unsupported"
check_reject_parity "$PROGS/map_text_key.suru" "bounded-unsupported"
check_reject_parity "$PROGS/map_text_value.suru" "bounded-unsupported"
check_reject_parity "$PROGS/map_bool_key.suru" "bounded-unsupported"
check_reject_parity "$PROGS/map_nested.suru" "bounded-unsupported"
check_reject_parity "$PROGS/map_alias.suru" "storage-escape"
check_reject_parity "$PROGS/set_alias.suru" "storage-escape"
check_reject_parity "$PROGS/set_nested_list.suru" "bounded-unsupported"
check_reject_parity "$PROGS/set_iter_mutate.suru" "storage-escape"
check_reject_parity "$PROGS/map_iter_mutate.suru" "storage-escape"
check_reject_parity "$PROGS/map_sorted_keys_unknown.suru" "unknown-storage"
check_reject_parity "$PROGS/map_sorted_keys_param.suru" "bounded-unsupported"
check_reject_parity "$PROGS/map_sorted_keys_text_value.suru" "bounded-unsupported"
check_reject_parity "$PROGS/map_alt_overflow.suru" "unknown-storage"

# Runtime failures: duplicate/missing map keys preserve empty stdout and
# report identical deterministic messages on both pipelines.
for spec in "map_dup_key|duplicate map key" "map_get_missing|map key missing" "map_replace_missing|map key missing"; do
    tn="${spec%%|*}"
    msg="${spec#*|}"
    SURU_BOUNDED_WRAP_ALLOC=1 "$SURU_BIN" build "$PROGS/$tn.suru" --bounded -o "$TMP/$tn.c" > "$TMP/$tn.cbuild" 2>&1
    set +e
    "$TMP/$tn.c" > "$TMP/$tn.co" 2> "$TMP/$tn.ce"
    rc_c=$?
    set -e
    [ "$rc_c" -eq 1 ] && [ ! -s "$TMP/$tn.co" ]
    grep -q "$msg" "$TMP/$tn.ce"
    "$DRIVER" "$PROGS/$tn.suru" --emit=llvm --bounded > "$TMP/$tn.ll" 2> "$TMP/$tn.se"
    /usr/lib/llvm-21/bin/opt -passes=verify -disable-output "$TMP/$tn.ll"
    /usr/lib/llvm-21/bin/llc -relocation-model=pic -filetype=obj "$TMP/$tn.ll" -o "$TMP/$tn.o"
    cc "$TMP/$tn.o" "$ROOT/build/runtime/libsuru-bounded-runtime.a" -o "$TMP/$tn.s" \
        -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc,--wrap=free \
        -Wl,-u,__wrap_malloc -Wl,-u,__wrap_calloc -Wl,-u,__wrap_realloc -Wl,-u,__wrap_free
    set +e
    "$TMP/$tn.s" > "$TMP/$tn.so" 2> "$TMP/$tn.serr"
    rc_s=$?
    set -e
    [ "$rc_s" -eq 1 ] && [ ! -s "$TMP/$tn.so" ]
    grep -q "$msg" "$TMP/$tn.serr"
done

# Exact stack-limit boundaries agree C/SURU (dense Map 16+cap*16, Set
# 16+cap*8, union capA+capB, sorted result cap = source capacity).
for spec in "map_literal 144 143" "set_literal 80 79" "set_algebra 464 463" "set_sorted 320 319" "set_eq 400 399"; do
    set -- $spec
    tn="$1"; ok="$2"; bad="$3"
    "$SURU_BIN" build "$PROGS/$tn.suru" --bounded --bounded-stack-limit=$ok \
        -o "$TMP/$tn.ok" > "$TMP/$tn.okc" 2>&1 || { echo "FAIL: $tn limit $ok C"; cat "$TMP/$tn.okc"; exit 1; }
    "$DRIVER" "$PROGS/$tn.suru" --emit=llvm --bounded --bounded-stack-limit=$ok \
        > "$TMP/$tn.ok.ll" 2> "$TMP/$tn.ok.se"
    set +e
    "$SURU_BIN" build "$PROGS/$tn.suru" --bounded --bounded-stack-limit=$bad \
        -o "$TMP/$tn.bad" > "$TMP/$tn.badc" 2>&1
    rc_bad_c=$?
    "$DRIVER" "$PROGS/$tn.suru" --emit=llvm --bounded --bounded-stack-limit=$bad \
        --diagnostics=structured > /dev/null 2> "$TMP/$tn.bad.se"
    rc_bad_s=$?
    set -e
    [ "$rc_bad_c" -ne 0 ] && grep -q "stack-limit-exceeded" "$TMP/$tn.badc"
    [ "$rc_bad_s" -eq 3 ] && grep -q "verify_failure class=stack-limit-exceeded" "$TMP/$tn.bad.se"
done

# Verifier OOM fail-closed on the bounded Map/Set path (C and SURU).
set +e
SURU_VERIFY_FAIL_ALLOC_AFTER=0 "$SURU_BIN" build "$PROGS/map_literal.suru" \
    --bounded -o "$TMP/ml_oom" > "$TMP/ml_oom.out" 2>&1
ml_oom_rc=$?
set -e
[ "$ml_oom_rc" -ne 0 ] && [ "$ml_oom_rc" -lt 128 ]
grep -q "verification-oom" "$TMP/ml_oom.out"
set +e
SURU_VERIFIER_MODE=1 SURU_TEST_ALLOC_FAIL_AFTER=0 "$DRIVER" "$PROGS/map_literal.suru" \
    --emit=llvm --bounded > "$TMP/ml_soom.ll" 2> "$TMP/ml_soom.err"
ml_soom_rc=$?
set -e
[ "$ml_soom_rc" -ne 0 ] && [ "$ml_soom_rc" -lt 128 ] && [ ! -s "$TMP/ml_soom.ll" ]
grep -q "verification-oom" "$TMP/ml_soom.err"

echo "bounded_programs: Int/Bool lists, globals, Text, List of Text, Map/Set capacity, bounds, rejection parity, allocation audit, stack limits, verifier OOM OK"
