#!/bin/sh
# LLVM backend memory / reliability / failure-path harness (0.11 M5).
#
# Checks the SURU-written LLVM backend path for:
#   1. leak-free driver runs (`SURU_RUNTIME_LEAK_CHECK=1`) over the corpus and
#      the full combined compiler source, with empty diagnostics;
#   2. deterministic repeated invocations;
#   3. a leak-checked run of an executable built through the new backend;
#   4. the sanitized C SIR adapter (`c_sir_sanitized`) over the combined SIR;
#   5. defined failure contracts: missing input, malformed SIR, unsupported
#      opcode, type/release/global/return/signature/terminator errors, and
#      invalid `.suru` sources (stage exit codes + one-line class);
#   6. script-level output failures preserve existing artifacts and never
#      overwrite inputs or leave partial output (temp + rename).
#
# Sanitizer results reduce risk but are not a formal memory-safety guarantee.
set -u
cd "$(dirname "$0")/.."
SURU="${SURU_BIN:-./build/compiler/suru}"
SURU_RUNTIME_ARCHIVE="${SURU_RUNTIME_ARCHIVE:-$PWD/build/runtime/libsuru-runtime.a}"
export SURU_RUNTIME_ARCHIVE
C_SIR_SANITIZED="${C_SIR_SANITIZED:-./build/tests/c_sir_sanitized}"
LLVM_BIN="${LLVM_BIN:-/usr/lib/llvm-21/bin}"
OPT="${OPT:-$LLVM_BIN/opt}"
LLC="${LLC:-$LLVM_BIN/llc}"
CC="${CC:-cc}"
RT="${SURU_RUNTIME_ARCHIVE:-./build/runtime/libsuru-runtime.a}"
TMP="$(mktemp -d /tmp/kilo/suru-llvm-reliability.XXXXXX)"
trap 'rm -rf "$TMP"' EXIT
fail=0; checks=0
note() { echo "[llvm-reliability] $*"; }
failc() { echo "FAIL: $*" >&2; fail=1; }

# ---- driver + combined compiler source ----------------------------------
if ! SURU_BIN="$SURU" MANIFEST=compiler/selfhost/units.driver.manifest \
        ./scripts/build-selfhost.sh "$TMP/driver" > "$TMP/build.log" 2>&1; then
    echo "FAIL: self-hosted driver build"; cat "$TMP/build.log"; exit 1
fi

COMBINED="$TMP/combined.suru"
: > "$COMBINED"
while IFS= read -r unit || [ -n "$unit" ]; do
    case "$unit" in ''|'#'*) continue ;; esac
    printf 'note{ unit: %s }\n' "$unit" >> "$COMBINED"
    cat "$unit" >> "$COMBINED"
    printf '\n' >> "$COMBINED"
done < compiler/selfhost/units.driver.manifest

# ---- 1. leak-free driver over the corpus --------------------------------
corpus_bad=0
while IFS= read -r f; do
    [ -n "$f" ] || continue
    if ! SURU_RUNTIME_LEAK_CHECK=1 "$TMP/driver" "$f" --emit=llvm \
            > /dev/null 2> "$TMP/leak.err"; then
        failc "driver leak/failure on $f: $(head -1 "$TMP/leak.err")"
        corpus_bad=$((corpus_bad + 1))
    elif [ -s "$TMP/leak.err" ]; then
        failc "driver printed diagnostics on $f: $(head -1 "$TMP/leak.err")"
        corpus_bad=$((corpus_bad + 1))
    fi
done < tests/selfhost/ir_corpus.txt
checks=$((checks + 1))
if [ "$corpus_bad" -ne 0 ]; then
    failc "driver leak check over corpus ($corpus_bad failures)"
else
    note "ok: driver leak-free over corpus"
fi

# ---- 2. repeated invocations deterministic and leak-free ----------------
checks=$((checks + 1))
rep_ok=1
i=1
while [ "$i" -le 3 ]; do
    if ! SURU_RUNTIME_LEAK_CHECK=1 "$TMP/driver" examples/functions.suru --emit=llvm \
            > "$TMP/rep.$i.out" 2> "$TMP/rep.$i.err"; then
        rep_ok=0
    fi
    [ -s "$TMP/rep.$i.err" ] && rep_ok=0
    i=$((i + 1))
done
if [ "$rep_ok" = 1 ] && cmp -s "$TMP/rep.1.out" "$TMP/rep.2.out" \
        && cmp -s "$TMP/rep.2.out" "$TMP/rep.3.out"; then
    note "ok: repeated invocations identical and leak-free"
else
    failc "repeated invocations differ or leaked"
fi

# ---- 3. leak-free driver over the full combined compiler source ---------
checks=$((checks + 1))
if ! SURU_RUNTIME_LEAK_CHECK=1 "$TMP/driver" "$COMBINED" --emit=llvm \
        > "$TMP/combined.ll" 2> "$TMP/combined.ll.err"; then
    failc "driver leak/failure on combined.suru --emit=llvm: $(head -1 "$TMP/combined.ll.err")"
elif [ -s "$TMP/combined.ll.err" ]; then
    failc "driver diagnostics on combined.suru --emit=llvm: $(head -1 "$TMP/combined.ll.err")"
else
    note "ok: driver leak-free on combined.suru --emit=llvm"
fi
checks=$((checks + 1))
if ! SURU_RUNTIME_LEAK_CHECK=1 "$TMP/driver" "$COMBINED" --emit=sir \
        > "$TMP/combined.sir" 2> "$TMP/combined.sir.err"; then
    failc "driver leak/failure on combined.suru --emit=sir: $(head -1 "$TMP/combined.sir.err")"
elif [ -s "$TMP/combined.sir.err" ]; then
    failc "driver diagnostics on combined.suru --emit=sir: $(head -1 "$TMP/combined.sir.err")"
else
    note "ok: driver leak-free on combined.suru --emit=sir"
fi

# ---- 4. leak-checked run of a new-backend-built executable --------------
checks=$((checks + 1))
if LLVM_DRIVER="$TMP/driver" ./scripts/build-llvm-backend.sh examples/hello.suru \
        -o "$TMP/hello_ll" > "$TMP/hello_ll.log" 2>&1; then
    out_ll="$(SURU_RUNTIME_LEAK_CHECK=1 "$TMP/hello_ll" 2>&1)"; rc=$?
    if [ "$rc" -ne 0 ] || [ "$out_ll" != "Hello, SURU!" ]; then
        failc "LLVM-built hello run failed (rc=$rc out='$out_ll')"
    else
        note "ok: LLVM-built executable runs leak-free"
    fi
else
    failc "LLVM backend build of hello.suru failed: $(head -1 "$TMP/hello_ll.log")"
fi

# ---- 5. sanitized C SIR adapter over the combined SIR -------------------
if [ -n "${C_SIR_SANITIZED:-}" ] && [ -x "$C_SIR_SANITIZED" ]; then
    checks=$((checks + 1))
    if ASAN_OPTIONS=detect_leaks=1:abort_on_error=1 \
            "$C_SIR_SANITIZED" --valid "$TMP/combined.sir" \
            > "$TMP/sanitized.out" 2>&1; then
        note "ok: sanitized C SIR adapter over combined SIR"
    else
        failc "sanitized C SIR adapter failed over combined SIR"
        tail -10 "$TMP/sanitized.out" >&2
    fi
else
    note "skip: sanitized C SIR adapter not available ($C_SIR_SANITIZED)"
fi

# ---- 6. failure contracts ------------------------------------------------
expect_fail() { # name want_rc want_class input
    name="$1"; want_rc="$2"; want_class="$3"; input="$4"
    checks=$((checks + 1))
    "$TMP/driver" "$input" --emit=llvm > "$TMP/f.out" 2> "$TMP/f.err"
    rc=$?
    got="$(head -1 "$TMP/f.err")"
    if [ "$rc" -ne "$want_rc" ] || [ "$got" != "$want_class" ]; then
        failc "$name: expected exit $want_rc '$want_class', got exit $rc '$got'"
    else
        note "ok: $name (exit $rc '$got')"
    fi
}

# missing input
expect_fail "missing input" 1 "cannot-read" "$TMP/does-not-exist.sir"
# malformed SIR fixtures (all 15)
badbad=0
for fx in tests/selfhost/sir_invalid/*.sir; do
    [ -f "$fx" ] || continue
    "$TMP/driver" "$fx" --emit=llvm > /dev/null 2> "$TMP/f.err"
    rc=$?
    got="$(head -1 "$TMP/f.err")"
    if [ "$rc" -eq 0 ] || [ -z "$got" ]; then
        failc "malformed SIR $fx was not rejected (rc=$rc)"
        badbad=$((badbad + 1))
    fi
done
checks=$((checks + 1))
if [ "$badbad" -eq 0 ]; then note "ok: 15 malformed SIR fixtures rejected"; else failc "malformed SIR rejection ($badbad failures)"; fi

# unsupported opcode (reader-level diagnostic)
expect_fail "unsupported opcode" 1 "invalid_sir" tests/selfhost/sir_invalid/bad_opcode.sir

# parseable SIR that fails verification -> exit 3 verify_failure
cat > "$TMP/v_type.sir" <<'EOF'
sir 1
fn _suru_entry Nothing
block entry
i op=const.i64 dest=%t0 dest_type=Int imm=1
i op=binop dest=%t1 dest_type=Bool name=and a=%t0 a_type=Int b=%t0 b_type=Int
i op=ret
end
EOF
expect_fail "type mismatch" 3 "verify_failure" "$TMP/v_type.sir"

cat > "$TMP/v_badrel.sir" <<'EOF'
sir 1
fn _suru_entry Nothing
block entry
i op=collection.release slot=x$1000 ty=Int
i op=ret
end
EOF
expect_fail "invalid release" 3 "verify_failure" "$TMP/v_badrel.sir"

cat > "$TMP/v_glob.sir" <<'EOF'
sir 1
fn _suru_entry Nothing
block entry
i op=global.load dest=%t0 dest_type=Int slot=nope$0
i op=ret
end
EOF
expect_fail "undefined global" 3 "verify_failure" "$TMP/v_glob.sir"

cat > "$TMP/v_immut.sir" <<'EOF'
sir 1
global g$0 g Int immutable
fn _suru_entry Nothing
block entry
i op=const.i64 dest=%t0 dest_type=Int imm=1
i op=global.store a=%t0 a_type=Int slot=g$0
i op=ret
end
EOF
expect_fail "immutable global store" 3 "verify_failure" "$TMP/v_immut.sir"

cat > "$TMP/v_ret.sir" <<'EOF'
sir 1
fn f Int
param x Int
block entry
i op=ret
end
EOF
expect_fail "bad return" 3 "verify_failure" "$TMP/v_ret.sir"

cat > "$TMP/v_sig.sir" <<'EOF'
sir 1
fn f Int
param x Int
block entry
i op=const.i64 dest=%t0 dest_type=Int imm=1
i op=ret a=%t0 a_type=Int
end
fn _suru_entry Nothing
block entry
i op=call dest=%t1 dest_type=Int name=f a_type=Int
i op=ret
end
EOF
expect_fail "bad signature" 3 "verify_failure" "$TMP/v_sig.sir"

cat > "$TMP/v_term.sir" <<'EOF'
sir 1
fn _suru_entry Nothing
block entry
i op=const.i64 dest=%t0 dest_type=Int imm=1
end
EOF
expect_fail "missing terminator" 3 "verify_failure" "$TMP/v_term.sir"

# invalid .suru sources -> stage failures
expect_fail "invalid source" 1 "invalid_source" tests/selfhost/fixtures/invalid_unexpected_char.suru
expect_fail "semantic failure" 1 "semantic_failure" tests/selfhost/fixtures/bi_argument_bad.suru

# ---- 7. output failure / atomic promotion --------------------------------
# Bad input never replaces a prior validated output or the emitted .ll.
checks=$((checks + 1))
printf 'validated-sentinel\n' > "$TMP/sentinel.out"
printf 'validated-ll\n' > "$TMP/sentinel.ll"
badhash_before="$(sha256sum "$TMP/v_type.sir" | awk '{print $1}')"
if LLVM_DRIVER="$TMP/driver" ./scripts/build-llvm-backend.sh "$TMP/v_type.sir" \
        -o "$TMP/sentinel.out" --ll "$TMP/sentinel.ll" > /dev/null 2>&1; then
    failc "failed LLVM build unexpectedly succeeded"
elif [ "$(cat "$TMP/sentinel.out")" != "validated-sentinel" ] ||
     [ "$(cat "$TMP/sentinel.ll")" != "validated-ll" ]; then
    failc "failed LLVM build overwrote prior validated output"
elif [ "$(sha256sum "$TMP/v_type.sir" | awk '{print $1}')" != "$badhash_before" ]; then
    failc "failed LLVM build modified the input SIR"
else
    note "ok: failed build preserves output, .ll, and input SIR"
fi

# Unwritable output path fails cleanly.
checks=$((checks + 1))
if LLVM_DRIVER="$TMP/driver" ./scripts/build-llvm-backend.sh examples/hello.suru \
        -o "$TMP/no-such-dir-xyz/out" > /dev/null 2>&1; then
    failc "build to nonexistent output directory unexpectedly succeeded"
else
    note "ok: unwritable output path rejected"
fi

# Successful build promotes the output executable.
checks=$((checks + 1))
if LLVM_DRIVER="$TMP/driver" ./scripts/build-llvm-backend.sh examples/hello.suru \
        -o "$TMP/promote.out" > /dev/null 2>&1 && [ -x "$TMP/promote.out" ]; then
    note "ok: successful build promotes executable"
else
    failc "successful build did not promote executable"
fi

if [ "$fail" = 0 ]; then
    echo "llvm reliability: $checks checks passed"
fi
exit "$fail"
