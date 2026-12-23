#!/bin/sh
# LLVM backend differential harness (0.11 M3).
#
# Builds the self-hosted driver from units.driver.manifest (using the current
# SURU compiler), then proves the SURU-written LLVM backend on the shared
# corpus (tests/selfhost/ir_corpus.txt):
#   1. Native differential: for every corpus program at -O0 and -O1, build
#      the reference with `suru build` and the new backend from the emitted
#      SIR (driver --emit=sir -> driver --emit=llvm -> llc -> cc); require
#      identical stdout, exit code, and `:LINE:`-normalized stderr.
#   2. LLVM validation: every emitted `.ll` passes `opt -passes=verify` and
#      `llc` object emission succeeds (also enforced by build-llvm-backend.sh).
#   3. Determinism: double emission is byte-identical, and `.suru` and `.sir`
#      inputs emit identical LLVM text.
#   4. Failure contract: malformed SIR fixtures are rejected with exit 1
#      (invalid_sir); a parseable but unverifiable SIR fails with exit 3
#      (verify_failure); a missing input fails with exit 1 (cannot-read).
#   5. Global/param slot shadowing regression (unindexed param/local slots
#      must not alias @g_<name> module globals).
#   6. `--emit=sir` on a valid file still works, and a malformed SIR input
#      is rejected by the LLVM mode.
set -u
cd "$(dirname "$0")/.."
SURU="${SURU_BIN:-./build/compiler/suru}"
LLVM_BIN="${LLVM_BIN:-/usr/lib/llvm-21/bin}"
OPT="${OPT:-$LLVM_BIN/opt}"
LLC="${LLC:-$LLVM_BIN/llc}"
CC="${CC:-cc}"
RT="${SURU_RUNTIME_ARCHIVE:-./build/runtime/libsuru-runtime.a}"
TMP="$(mktemp -d /tmp/kilo/suru-llvm-backend.XXXXXX)"
trap 'rm -rf "$TMP"' EXIT
fail=0; checks=0
n_corpus=54

# Build self-hosted driver from current source
if ! SURU_BIN="$SURU" MANIFEST=compiler/selfhost/units.driver.manifest \
        ./scripts/build-selfhost.sh "$TMP/driver" > "$TMP/build.log" 2>&1; then
    echo "FAIL: self-hosted driver build"
    cat "$TMP/build.log"
    exit 1
fi
echo "driver: $TMP/driver built"

norm() { sed -E 's/:[0-9][0-9]*:/:LINE:/' "$1"; }

# --- 1. Corpus native differential (-O0/-O1 via SIR input) ---------------
echo "=== corpus native differential (SIR -> LLVM backend) ==="
n=0; npass=0
while IFS= read -r f; do
    [ -n "$f" ] || continue
    n=$((n + 1))
    base="$(basename "$f" .suru)"
    "$TMP/driver" "$f" --emit=sir > "$TMP/$base.sir" 2> "$TMP/emit.err"
    erc=$?
    if [ "$erc" -ne 0 ] || [ -s "$TMP/emit.err" ]; then
        echo "  FAIL: emit SIR $f (rc=$erc): $(head -1 "$TMP/emit.err")"
        fail=1; continue
    fi
    for lvl in 0 1; do
        if ! "$SURU" build "$f" -o "$TMP/ref" "-O$lvl" > /dev/null 2> "$TMP/refb.err"; then
            echo "  FAIL: reference build -O$lvl $f: $(head -1 "$TMP/refb.err")"
            fail=1; continue
        fi
        if ! LLVM_DRIVER="$TMP/driver" ./scripts/build-llvm-backend.sh \
                "$TMP/$base.sir" -o "$TMP/llv" "-O$lvl" \
                > /dev/null 2> "$TMP/llvb.err"; then
            echo "  FAIL: llvm build -O$lvl $f: $(head -1 "$TMP/llvb.err")"
            fail=1; continue
        fi
        (cd "$(pwd)" && ./"$TMP/ref" > "$TMP/ref.out" 2> "$TMP/ref.err"); rr=$?
        (cd "$(pwd)" && SURU_RUNTIME_LEAK_CHECK=1 ./"$TMP/llv" > "$TMP/llv.out" 2> "$TMP/llv.err"); lr=$?
        norm "$TMP/ref.err" > "$TMP/ref.err.n"
        norm "$TMP/llv.err" > "$TMP/llv.err.n"
        if [ "$rr" -ne "$lr" ] ||
           ! cmp -s "$TMP/ref.out" "$TMP/llv.out" ||
           ! cmp -s "$TMP/ref.err.n" "$TMP/llv.err.n"; then
            echo "  FAIL: -O$lvl $f (ref_exit=$rr llvm_exit=$lr)"
            echo "    stdout:"; diff "$TMP/ref.out" "$TMP/llv.out" | head -5
            echo "    stderr:"; diff "$TMP/ref.err.n" "$TMP/llv.err.n" | head -5
            fail=1
        else
            npass=$((npass + 1))
        fi
    done
done < tests/selfhost/ir_corpus.txt
checks=$((checks + 1))
if [ "$n" != "$n_corpus" ]; then
    echo "FAIL: expected $n_corpus corpus programs (got $n)"; fail=1
fi
if [ "$fail" = 0 ]; then
    echo "  corpus: $n_corpus programs x 2 levels, $npass equivalent"
fi

# --- 2+3. LLVM validation + determinism over the corpus -------------------
echo "=== LLVM emission validation + determinism ==="
emerrors=0
while IFS= read -r f; do
    [ -n "$f" ] || continue
    base="$(basename "$f" .suru)"
    "$TMP/driver" "$f" --emit=llvm > "$TMP/$base.a.ll" 2>> "$TMP/emit.err"
    rc=$?
    "$TMP/driver" "$f" --emit=llvm > "$TMP/$base.b.ll" 2>> "$TMP/emit.err"
    rc2=$?
    if [ "$rc" -ne 0 ] || [ "$rc2" -ne 0 ]; then
        echo "  FAIL: $f --emit=llvm (rc=$rc/$rc2)"; emerrors=$((emerrors + 1)); continue
    fi
    if ! cmp -s "$TMP/$base.a.ll" "$TMP/$base.b.ll"; then
        echo "  FAIL: $f --emit=llvm not deterministic"; emerrors=$((emerrors + 1))
    fi
    if ! cmp -s "$TMP/$base.a.ll" "$TMP/$base.sir.ll" 2>/dev/null; then
        "$TMP/driver" "$TMP/$base.sir" --emit=llvm > "$TMP/$base.sir.ll" 2>/dev/null
        if ! cmp -s "$TMP/$base.a.ll" "$TMP/$base.sir.ll"; then
            echo "  FAIL: $f .suru and .sir emissions differ"; emerrors=$((emerrors + 1))
        fi
    fi
    if ! "$OPT" -passes=verify -disable-output "$TMP/$base.a.ll" 2>> "$TMP/opt.err"; then
        echo "  FAIL: $f opt -passes=verify"; emerrors=$((emerrors + 1))
    fi
    if ! "$LLC" -relocation-model=pic -filetype=obj "$TMP/$base.a.ll" -o "$TMP/$base.o" 2>> "$TMP/llc.err"; then
        echo "  FAIL: $f llc"; emerrors=$((emerrors + 1))
    fi
done < tests/selfhost/ir_corpus.txt
checks=$((checks + 1))
if [ "$emerrors" -gt 0 ]; then
    echo "FAIL: $emerrors --emit=llvm/validation/determinism failures"; fail=1
else
    echo "  emission + opt verify + llc + determinism: all passed"
fi

# --- 4. Invalid SIR rejection ---------------------------------------------
echo "=== malformed SIR rejection ==="
badok=0; badn=0
for fx in tests/selfhost/sir_invalid/*.sir; do
    [ -f "$fx" ] || continue
    badn=$((badn + 1))
    "$TMP/driver" "$fx" --emit=llvm > "$TMP/rej.out" 2> "$TMP/rej.err"
    rc=$?
    if [ "$rc" -eq 0 ] || [ ! -s "$TMP/rej.err" ]; then
        echo "  FAIL: $fx not rejected (rc=$rc)"
    else
        badok=$((badok + 1))
    fi
done
checks=$((checks + 1))
if [ "$badn" != 15 ] || [ "$badok" != "$badn" ]; then
    echo "FAIL: malformed SIR rejection ($badok/$badn)"; fail=1
else
    echo "  malformed SIR: $badok/$badn rejected"
fi

# parseable but unverifiable SIR -> verify_failure (exit 3)
printf 'sir 1\nfn f Int\nparam x Int\nblock entry\ni op=ret\nend\n' > "$TMP/vfy_bad.sir"
"$TMP/driver" "$TMP/vfy_bad.sir" --emit=llvm > /dev/null 2> "$TMP/vfy.err"
rc=$?
checks=$((checks + 1))
if [ "$rc" -ne 3 ] || ! grep -q '^verify_failure$' "$TMP/vfy.err"; then
    echo "FAIL: unverifiable SIR -> expected exit 3 verify_failure (rc=$rc, err=$(cat "$TMP/vfy.err"))"
    fail=1
else
    echo "  unverifiable SIR rejected (exit 3 verify_failure)"
fi

# missing input -> cannot-read (exit 1)
"$TMP/driver" "$TMP/does-not-exist.sir" --emit=llvm > /dev/null 2> "$TMP/miss.err"
rc=$?
checks=$((checks + 1))
if [ "$rc" -ne 1 ] || ! grep -q '^cannot-read$' "$TMP/miss.err"; then
    echo "FAIL: missing input -> expected exit 1 cannot-read (rc=$rc, err=$(cat "$TMP/miss.err"))"
    fail=1
else
    echo "  missing input rejected (exit 1 cannot-read)"
fi

# --- 5. Global/param slot shadowing regression ----------------------------
# A function parameter or local with the same plain name as a module global
# (e.g. the driver's global `arg` and check_arg_def_type's parameter `arg`)
# must still live in its own alloca, not alias @g_<name>.
echo "=== global/param slot shadowing ==="
cat > "$TMP/shadow.suru" <<'EOF'
weave f taking arg as Text
    show arg
finish weave
vary arg as text{global}
invoke f using text{param}
show arg
EOF
"$TMP/driver" "$TMP/shadow.suru" --emit=llvm > "$TMP/shadow.ll" 2>/dev/null
checks=$((checks + 1))
if ! "$OPT" -passes=verify -disable-output "$TMP/shadow.ll" 2>/dev/null; then
    echo "FAIL: shadow.ll opt verification"; fail=1
elif ! "$LLC" -relocation-model=pic -filetype=obj "$TMP/shadow.ll" -o "$TMP/shadow.o" 2>/dev/null \
     || ! "$CC" "$TMP/shadow.o" "$RT" -o "$TMP/shadow_exe" 2>/dev/null; then
    echo "FAIL: shadow build"; fail=1
else
    out_sh="$(SURU_RUNTIME_LEAK_CHECK=1 "$TMP/shadow_exe" 2>&1)"; sh_rc=$?
    if [ "$sh_rc" -ne 0 ] || [ "$out_sh" != "$(printf 'param\nglobal')" ]; then
        echo "FAIL: shadow output mismatch (rc=$sh_rc)"
        echo "$out_sh" | sed 's/^/  /'
        fail=1
    else
        echo "  shadow OK"
    fi
fi

# --- 6. --emit=sir on valid file still works ------------------------------
echo "=== --emit=sir regression ==="
"$TMP/driver" examples/hello.suru --emit=sir > "$TMP/sir.out" 2>/dev/null
checks=$((checks + 1))
rc=$?
if [ "$rc" -ne 0 ] || ! grep -q '^sir 1$' "$TMP/sir.out"; then
    echo "FAIL: --emit=sir on valid file (rc=$rc)"
    head -3 "$TMP/sir.out"
    fail=1
else
    echo "  --emit=sir OK"
fi

# --- Final report --------------------------------------------------------
echo ""
if [ "$fail" = 0 ]; then
    echo "llvm backend: $checks checks passed ($n_corpus programs, $((n_corpus * 2)) native builds)"
fi
exit "$fail"
