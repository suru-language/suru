#!/bin/sh
# CLI behavior tests (0.2 M6): command forms, exit codes, invalid options.
set -u
cd "$(dirname "$0")/.."
SURU="${SURU_BIN:-./build/compiler/suru}"
SURU_RUNTIME_ARCHIVE="${SURU_RUNTIME_ARCHIVE:-$PWD/build/runtime/libsuru-runtime.a}"
export SURU_RUNTIME_ARCHIVE
TMP="$(mktemp -d /tmp/kilo/suru-cli.XXXXXX)"
trap 'rm -rf "$TMP"' EXIT
fail=0
checks=0

expect_rc() { # desc expected_rc actual_rc
    checks=$((checks + 1))
    if [ "$2" != "$3" ]; then
        echo "FAIL: $1 (expected rc=$2, got rc=$3)"
        fail=1
    fi
}

cat > "$TMP/ok.suru" <<'EOF'
show text{cli ok}
EOF
cat > "$TMP/bad.suru" <<'EOF'
show undefined_name
EOF

"$SURU" version >/dev/null 2>&1; expect_rc "version" 0 $?
"$SURU" tokens "$TMP/ok.suru" >/dev/null 2>&1; expect_rc "tokens valid" 0 $?
"$SURU" check "$TMP/ok.suru" >/dev/null 2>&1; expect_rc "check valid" 0 $?
"$SURU" check "$TMP/bad.suru" >/dev/null 2>&1; expect_rc "check invalid" 1 $?
"$SURU" check "$TMP/missing.suru" >/dev/null 2>&1; expect_rc "check missing file" 1 $?
"$SURU" ir "$TMP/ok.suru" >/dev/null 2>&1; expect_rc "ir default" 0 $?
"$SURU" ir "$TMP/ok.suru" --optimized >/dev/null 2>&1; expect_rc "ir optimized" 0 $?
"$SURU" ir "$TMP/ok.suru" --bogus >/dev/null 2>&1; expect_rc "ir bad option" 2 $?
"$SURU" build "$TMP/ok.suru" -o "$TMP/ok.exe" >/dev/null 2>&1; expect_rc "build -o" 0 $?
"$SURU" build "$TMP/ok.suru" -O0 -o "$TMP/ok0.exe" >/dev/null 2>&1; expect_rc "build -O0" 0 $?
"$SURU" build "$TMP/ok.suru" -O1 -o "$TMP/ok1.exe" >/dev/null 2>&1; expect_rc "build -O1" 0 $?
"$SURU" build "$TMP/ok.suru" -O2 >/dev/null 2>&1; expect_rc "build -O2 rejected" 2 $?
"$SURU" build "$TMP/ok.suru" --weird >/dev/null 2>&1; expect_rc "build bad option" 2 $?
"$SURU" run "$TMP/ok.suru" >/dev/null 2>&1; expect_rc "run" 0 $?
"$SURU" run "$TMP/ok.suru" -O1 >/dev/null 2>&1; expect_rc "run -O1" 0 $?
"$SURU" run "$TMP/bad.suru" >/dev/null 2>&1; expect_rc "run invalid program" 1 $?
"$SURU" bogus-command >/dev/null 2>&1; expect_rc "unknown command" 2 $?
"$SURU" >/dev/null 2>&1; expect_rc "no args" 2 $?

# output correctness through run
out="$("$SURU" run "$TMP/ok.suru" 2>/dev/null | tail -1)"
checks=$((checks + 1))
if [ "$out" != "cli ok" ]; then
    echo "FAIL: run output (got '$out')"
    fail=1
fi

cat > "$TMP/ok.sir" <<'EOF'
sir 1
fn _suru_entry Nothing
block entry
i op=const.text dest=%t0 dest_type=Text imm=cli\sok
i op=show a=%t0 a_type=Text
i op=ret
end
EOF
cat > "$TMP/bad.sir" <<'EOF'
sir 1
fn f Nothing
block entry
i op=frobnicate
i op=ret
end
EOF

# ---- SIR 1 commands (0.9 M7/M8) ---------------------------------------
"$SURU" sir-dump "$TMP/ok.sir" >/dev/null 2>&1; expect_rc "sir-dump valid" 0 $?
"$SURU" sir-dump "$TMP/bad.sir" >/dev/null 2>&1; expect_rc "sir-dump malformed" 3 $?
"$SURU" sir-dump "$TMP/missing.sir" >/dev/null 2>&1; expect_rc "sir-dump missing file" 3 $?
"$SURU" sir-verify "$TMP/ok.sir" >/dev/null 2>&1; expect_rc "sir-verify valid" 0 $?
"$SURU" sir-verify "$TMP/bad.sir" >/dev/null 2>&1; expect_rc "sir-verify malformed" 0 $?
"$SURU" sir-build "$TMP/ok.sir" -o "$TMP/ok_sir.exe" >/dev/null 2>&1; expect_rc "sir-build valid" 0 $?
"$SURU" sir-build "$TMP/ok.sir" -o "$TMP/ok_sir1.exe" -O1 >/dev/null 2>&1; expect_rc "sir-build -O1" 0 $?
"$SURU" sir-build "$TMP/bad.sir" -o "$TMP/bad_sir.exe" >/dev/null 2>&1; expect_rc "sir-build malformed" 3 $?
"$SURU" sir-build "$TMP/ok.sir" --weird >/dev/null 2>&1; expect_rc "sir-build bad option" 2 $?
"$SURU" sir-build >/dev/null 2>&1; expect_rc "sir-build no file" 2 $?

# output correctness through a SIR-built binary
out="$("$TMP/ok_sir.exe" 2>/dev/null)"
checks=$((checks + 1))
if [ "$out" != "cli ok" ]; then
    echo "FAIL: sir-build run output (got '$out')"
    fail=1
fi

if [ "$fail" = 0 ]; then
    echo "cli: $checks checks passed"
fi
exit "$fail"
