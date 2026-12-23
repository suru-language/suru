#!/bin/sh
# LLVM backend differential harness (0.11 M3).
#
# Builds the self-hosted driver from units.driver.manifest (using the current
# SURU compiler), then:
#   - Runs --emit=llvm on every program in tests/programs/valid/ and verifies
#     opt -passes=verify accepts every .ll
#   - Compiles one representative program through llc+cc and verifies it
#     behaves identically to `suru build`
#   - Verifies --emit=llvm is deterministic (two runs are byte-identical)
#   - Verifies --emit=sir still works
#   - Verifies --emit=llvm on invalid source is rejected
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

# Build self-hosted driver from current source
if ! SURU_BIN="$SURU" MANIFEST=compiler/selfhost/units.driver.manifest \
        ./scripts/build-selfhost.sh "$TMP/driver" > "$TMP/build.log" 2>&1; then
    echo "FAIL: self-hosted driver build"
    cat "$TMP/build.log"
    exit 1
fi
echo "driver: $TMP/driver built"

# Collect valid SURU programs
PROGRAMS=""
for f in tests/programs/valid/*.suru; do
    [ -f "$f" ] || continue
    PROGRAMS="$PROGRAMS $f"
done
if [ -z "$PROGRAMS" ]; then
    echo "FAIL: no valid programs found in tests/programs/valid/"
    exit 1
fi

# --- --emit=llvm on all valid programs, opt verification -----------------
echo "=== LLVM emission + opt verification ==="
errors=0
for f in $PROGRAMS; do
    name="$(basename "$f")"
    "$TMP/driver" "$f" --emit=llvm > "$TMP/$name.ll" 2>> "$TMP/err"
    rc=$?
    if [ "$rc" -ne 0 ]; then
        echo "  FAIL: $f --emit=llvm (rc=$rc)"
        cat "$TMP/err" | head -3
        errors=$((errors + 1))
        continue
    fi
    if ! "$OPT" -passes=verify -disable-output "$TMP/$name.ll" 2>> "$TMP/opt_err"; then
        echo "  FAIL: $f opt -passes=verify"
        cat "$TMP/opt_err" | head -3
        errors=$((errors + 1))
        continue
    fi
    printf "  OK: %s\n" "$name"
done
checks=$((checks + 1))
if [ "$errors" -gt 0 ]; then
    echo "FAIL: $errors --emit=llvm/opt failures"
    fail=1
else
    echo "  --emit=llvm + opt: all passed"
fi

# --- Compile hello.suru through llc+cc and verify stdout/stderr/exit ---
echo "=== hello.suru end-to-end ==="
"$TMP/driver" examples/hello.suru --emit=llvm > "$TMP/hello.ll" 2>/dev/null
if ! "$OPT" -passes=verify -disable-output "$TMP/hello.ll" 2>/dev/null; then
    echo "FAIL: hello.ll opt verification"; fail=1
else
    echo "  opt OK"
fi
if ! "$LLC" -relocation-model=pic -filetype=obj "$TMP/hello.ll" -o "$TMP/hello.o" 2>/dev/null; then
    echo "FAIL: llc"; fail=1
else
    echo "  llc OK"
fi
if ! "$CC" "$TMP/hello.o" "$RT" -o "$TMP/hello_exe" 2>/dev/null; then
    echo "FAIL: cc link"; fail=1
else
    echo "  cc link OK"
fi
# Compare stdout/stderr/exit with suru build
out_ll="$("$TMP/hello_exe" 2>/dev/null)"; ll_rc=$?
"$SURU" build examples/hello.suru -o "$TMP/hello_c_exe" >/dev/null 2>&1
out_c="$(cd "$TMP" && ./hello_c_exe 2>/dev/null)"; c_rc=$?
checks=$((checks + 1))
if [ "$out_ll" != "$out_c" ] || [ "$ll_rc" != "$c_rc" ]; then
    echo "FAIL: hello.suru output mismatch"
    echo "  LLVM: stdout='$out_ll' rc=$ll_rc"
    echo "  C:    stdout='$out_c' rc=$c_rc"
    fail=1
else
    echo "  output match: stdout='$out_ll' rc=$ll_rc"
fi

# --- Determinism: second --emit=llvm run is byte-identical -------------
echo "=== determinism ==="
"$TMP/driver" examples/hello.suru --emit=llvm > "$TMP/hello2.ll" 2>/dev/null
checks=$((checks + 1))
if ! cmp -s "$TMP/hello.ll" "$TMP/hello2.ll"; then
    echo "FAIL: --emit=llvm is not deterministic"
    diff "$TMP/hello.ll" "$TMP/hello2.ll" | head -10
    fail=1
else
    echo "  determinism OK"
fi

# --- Param/local slot shadowing a module global -------------------------
# A function parameter or local with the same plain name as a module global
# (e.g. the driver's global `arg` and check_arg_def_type's parameter `arg`)
# must still live in its own alloca, not alias @g_<name>. Regression for the
# self-hosted LLVM backend's global-slot lookup.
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

# --- --emit=sir on valid file still works -------------------------------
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

# --- --emit=llvm on invalid source is rejected -------------------------
echo "=== --emit=llvm on invalid SIR ==="
# Use an intentionally malformed .sir file (missing required fields)
printf 'garbage line that is not valid sir\n' > "$TMP/bad.sir"
"$TMP/driver" "$TMP/bad.sir" --emit=llvm > /dev/null 2>> "$TMP/err"
rc=$?
checks=$((checks + 1))
if [ "$rc" -eq 0 ]; then
    echo "FAIL: --emit=llvm on bad SIR should fail (rc=0)"
    fail=1
else
    echo "  bad SIR rejected (rc=$rc)"
fi

# --- Final report ------------------------------------------------------
echo ""
if [ "$fail" = 0 ]; then
    echo "llvm backend: $checks checks passed"
fi
exit "$fail"
