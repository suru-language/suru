#!/bin/sh
# Differential self-hosted filesystem-mode harness (0.9 M2).
#
# Builds the self-hosted semantic and IR frontends, then runs them with
# `--real` over module fixtures whose imports must be resolved relative to
# the importing file (file_exists + read_text), and compares against the C
# reference (`c_semantic_dump`, `suru ir`).
set -u
cd "$(dirname "$0")/.."
SURU="${SURU_BIN:-./build/compiler/suru}"
C_SEMANTIC="${C_SEMANTIC_BIN:-./build/tests/c_semantic_dump}"
TMP="$(mktemp -d /tmp/kilo/suru-selfhost-real.XXXXXX)"
trap 'rm -rf "$TMP"' EXIT
fail=0; checks=0

FIXTURES="tests/selfhost/fixtures/real_use_lib.suru \
tests/selfhost/fixtures/real_use_mid.suru \
tests/selfhost/fixtures/real_missing.suru \
tests/selfhost/fixtures/real_cycle_a.suru \
tests/selfhost/fixtures/real_dup_use.suru \
tests/selfhost/fixtures/real_use_privlib.suru \
tests/selfhost/fixtures/real_unimported.suru"

if ! SURU_BIN="$SURU" MANIFEST=compiler/selfhost/units.semantic.manifest \
        ./scripts/build-selfhost.sh "$TMP/semantic" > "$TMP/sem-build.log" 2>&1; then
    echo "FAIL: self-hosted semantic frontend build"; cat "$TMP/sem-build.log"; exit 1
fi
if ! SURU_BIN="$SURU" MANIFEST=compiler/selfhost/units.ir.manifest \
        ./scripts/build-selfhost.sh "$TMP/ir" > "$TMP/ir-build.log" 2>&1; then
    echo "FAIL: self-hosted IR frontend build"; cat "$TMP/ir-build.log"; exit 1
fi

# --- semantic: real mode vs the C analyzer -----------------------------
if ! "$TMP/semantic" --real $FIXTURES > "$TMP/sem-suru.out" 2> "$TMP/sem-suru.err"; then
    echo "FAIL: self-hosted semantic real-mode run"; cat "$TMP/sem-suru.err"; exit 1
fi
checks=$((checks + 1))
if [ -s "$TMP/sem-suru.err" ]; then
    echo "FAIL: self-hosted semantic real-mode diagnostics:"; cat "$TMP/sem-suru.err"; fail=1
fi

"$C_SEMANTIC" $FIXTURES > "$TMP/sem-c.out" 2>/dev/null
checks=$((checks + 1))
if ! cmp -s "$TMP/sem-c.out" "$TMP/sem-suru.out"; then
    echo "FAIL: real-mode semantic output differs from the C analyzer"
    diff "$TMP/sem-c.out" "$TMP/sem-suru.out" | head -40
    fail=1
fi

# --- IR: real mode vs `suru ir` (valid module graphs) ------------------
IR_FIXTURES="tests/selfhost/fixtures/real_use_lib.suru \
tests/selfhost/fixtures/real_use_mid.suru"

: > "$TMP/ir-c.out"
for f in $IR_FIXTURES; do
    "$SURU" ir "$f" >> "$TMP/ir-c.out" 2>&1
done
"$TMP/ir" --real $IR_FIXTURES > "$TMP/ir-suru.out" 2> "$TMP/ir-suru.err"
checks=$((checks + 1))
if [ -s "$TMP/ir-suru.err" ]; then
    echo "FAIL: self-hosted IR real-mode diagnostics:"; cat "$TMP/ir-suru.err"; fail=1
fi
checks=$((checks + 1))
if ! cmp -s "$TMP/ir-c.out" "$TMP/ir-suru.out"; then
    echo "FAIL: real-mode IR output differs from the C compiler"
    diff "$TMP/ir-c.out" "$TMP/ir-suru.out" | head -40
    fail=1
fi

# --- loader errors: real mode reports the defined classes. The corpus
# driver keeps the stream contract (ERROR parse / SEMERR parse, exit 0) --
LOADER_ERRORS="tests/selfhost/fixtures/real_missing.suru \
tests/selfhost/fixtures/real_cycle_a.suru \
tests/selfhost/fixtures/real_dup_use.suru \
tests/selfhost/fixtures/real_use_privlib.suru \
tests/selfhost/fixtures/real_unimported.suru"

for f in $LOADER_ERRORS; do
    checks=$((checks + 1))
    "$TMP/ir" --real "$f" > "$TMP/ir-err.out" 2>/dev/null
    if ! grep -q "^ERROR parse$" "$TMP/ir-err.out"; then
        echo "FAIL: real-mode IR should print ERROR parse for $f"
        fail=1
    fi
    checks=$((checks + 1))
    "$TMP/semantic" --real "$f" > "$TMP/sem-err.out" 2>/dev/null
    if ! grep -q "^SEMERR parse$" "$TMP/sem-err.out"; then
        echo "FAIL: real-mode semantic should print SEMERR parse for $f"
        fail=1
    fi
done

# --- semantic failures surface with their own class in real-mode IR ----
SEM_FAILS="tests/selfhost/fixtures/bi_argument_bad.suru \
tests/selfhost/fixtures/bi_fail_with_value.suru \
tests/selfhost/fixtures/bi_file_exists_bad.suru"

for f in $SEM_FAILS; do
    checks=$((checks + 1))
    "$TMP/ir" --real "$f" > "$TMP/ir-sem.out" 2>/dev/null
    if "$SURU" ir "$f" > /dev/null 2> "$TMP/c-sem.err"; then
        echo "FAIL: C reference should reject $f"; fail=1
    fi
    case "$(cat "$TMP/c-sem.err")" in
        *"does not return a value"*)
            want="nothing_value" ;;
        *"argument"*|*"requires a Text"*)
            want="argument_type" ;;
        *)
            want="nothing_value" ;;
    esac
    if ! grep -q "^ERROR $want$" "$TMP/ir-sem.out"; then
        echo "FAIL: real-mode IR should print ERROR $want for $f"
        cat "$TMP/ir-sem.out"
        fail=1
    fi
done

# --- determinism: run the semantic frontend twice ---------------------
"$TMP/semantic" --real $FIXTURES > "$TMP/sem-suru2.out" 2>/dev/null
checks=$((checks + 1))
if ! cmp -s "$TMP/sem-suru.out" "$TMP/sem-suru2.out"; then
    echo "FAIL: real-mode semantic output is not deterministic"; fail=1
fi

if [ "$fail" = 0 ]; then
    echo "selfhost real: $checks checks passed"
fi
exit "$fail"
