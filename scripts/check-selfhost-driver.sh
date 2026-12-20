#!/bin/sh
# Integrated self-hosted driver harness (0.9 M9).
#
# Builds the integrated driver (modules -> lex -> parse -> semantic -> IR ->
# verify -> optimize -> verify -> SIR) and checks every emit mode:
#   --emit=ast       vs c_parser_dump     over tests/selfhost/parser_corpus.txt
#   --emit=sem       vs c_semantic_dump   over tests/selfhost/semantic_corpus.txt
#   --emit=ir        vs `suru ir`         over tests/selfhost/ir_corpus.txt
#   --emit=ir-verified == --emit=ir
#   --emit=optimized vs `suru ir --optimized` over the ir corpus
# plus byte-for-byte determinism (two identical runs) and the `sir` mode
# failure contract (fail_with stage exit codes, one-line class on stderr).
set -u
cd "$(dirname "$0")/.."
SURU="${SURU_BIN:-./build/compiler/suru}"
C_PARSER="${C_PARSER_BIN:-./build/tests/c_parser_dump}"
C_SEMANTIC="${C_SEMANTIC_BIN:-./build/tests/c_semantic_dump}"
TMP="$(mktemp -d /tmp/kilo/suru-selfhost-driver.XXXXXX)"
trap 'rm -rf "$TMP"' EXIT
fail=0; checks=0

if ! SURU_BIN="$SURU" MANIFEST=compiler/selfhost/units.driver.manifest \
        ./scripts/build-selfhost.sh "$TMP/driver" > "$TMP/build.log" 2>&1; then
    echo "FAIL: integrated driver build"; cat "$TMP/build.log"; exit 1
fi

run_corpus() { # mode corpus outfile -> driver per-file, stdout into outfile
    mode="$1"; corpus="$2"; outf="$3"
    : > "$outf"
    while IFS= read -r f; do
        [ -n "$f" ] || continue
        "$TMP/driver" "$f" "--emit=$mode" >> "$outf" 2>> "$TMP/err"
    done < "$corpus"
}

# --- --emit=ast vs c_parser_dump ----------------------------------------
P_FIXTURES="$(grep -v '^[[:space:]]*$' tests/selfhost/parser_corpus.txt | tr '\n' ' ')"
: > "$TMP/err"
run_corpus ast tests/selfhost/parser_corpus.txt "$TMP/ast.out"
$C_PARSER $P_FIXTURES > "$TMP/c.out" 2>/dev/null
checks=$((checks + 1))
if ! cmp -s "$TMP/ast.out" "$TMP/c.out"; then
    echo "FAIL: --emit=ast differs from c_parser_dump"
    diff "$TMP/ast.out" "$TMP/c.out" | head -20
    fail=1
fi

# --- --emit=sem vs c_semantic_dump (real module mode) -------------------
S_FIXTURES="$(grep -v '^[[:space:]]*$' tests/selfhost/semantic_corpus.txt | tr '\n' ' ')"
: > "$TMP/err"
run_corpus sem tests/selfhost/semantic_corpus.txt "$TMP/sem.out"
$C_SEMANTIC $S_FIXTURES > "$TMP/c.out" 2>/dev/null
checks=$((checks + 1))
if ! cmp -s "$TMP/sem.out" "$TMP/c.out"; then
    echo "FAIL: --emit=sem differs from c_semantic_dump"
    diff "$TMP/sem.out" "$TMP/c.out" | head -20
    fail=1
fi

# --- --emit=ir vs `suru ir` ---------------------------------------------
I_FIXTURES="$(grep -v '^[[:space:]]*$' tests/selfhost/ir_corpus.txt | tr '\n' ' ')"
: > "$TMP/err"
run_corpus ir tests/selfhost/ir_corpus.txt "$TMP/ir.out"
: > "$TMP/c.out"
for f in $I_FIXTURES; do "$SURU" ir "$f" >> "$TMP/c.out" 2>&1; done
checks=$((checks + 1))
if ! cmp -s "$TMP/ir.out" "$TMP/c.out"; then
    echo "FAIL: --emit=ir differs from suru ir"
    diff "$TMP/ir.out" "$TMP/c.out" | head -20
    fail=1
fi

# --- --emit=ir-verified equals --emit=ir ---------------------------------
: > "$TMP/err"
run_corpus ir-verified tests/selfhost/ir_corpus.txt "$TMP/irv.out"
checks=$((checks + 1))
if ! cmp -s "$TMP/irv.out" "$TMP/ir.out"; then
    echo "FAIL: --emit=ir-verified differs from --emit=ir"; fail=1
fi

# --- --emit=optimized vs `suru ir --optimized` ---------------------------
: > "$TMP/err"
run_corpus optimized tests/selfhost/ir_corpus.txt "$TMP/opt.out"
: > "$TMP/c.out"
for f in $I_FIXTURES; do "$SURU" ir "$f" --optimized >> "$TMP/c.out" 2>&1; done
checks=$((checks + 1))
if ! cmp -s "$TMP/opt.out" "$TMP/c.out"; then
    echo "FAIL: --emit=optimized differs from suru ir --optimized"
    diff "$TMP/opt.out" "$TMP/c.out" | head -20
    fail=1
fi

# --- determinism: a second --emit=ir run is byte-identical ---------------
: > "$TMP/err"
run_corpus ir tests/selfhost/ir_corpus.txt "$TMP/ir2.out"
checks=$((checks + 1))
if ! cmp -s "$TMP/ir.out" "$TMP/ir2.out"; then
    echo "FAIL: --emit=ir is not deterministic"; fail=1
fi

# --- --emit=sir failure contract -----------------------------------------
"$TMP/driver" examples/hello.suru --emit=sir > "$TMP/sir.out" 2>/dev/null
checks=$((checks + 1))
if [ "$?" -ne 0 ] || ! grep -q '^sir 1$' "$TMP/sir.out"; then
    echo "FAIL: --emit=sir on a valid file"; fail=1
fi
checks=$((checks + 1))
"$TMP/driver" tests/selfhost/fixtures/bi_fail_with_value.suru --emit=sir \
    > /dev/null 2> "$TMP/sir-err.out"
rc=$?
if [ "$rc" -ne 1 ] || ! grep -q '^semantic_failure$' "$TMP/sir-err.out"; then
    echo "FAIL: --emit=sir semantic failure (rc=$rc, err=$(cat "$TMP/sir-err.out"))"
    fail=1
fi
checks=$((checks + 1))
"$TMP/driver" tests/selfhost/fixtures/missing_module.suru --emit=sir \
    > /dev/null 2> "$TMP/sir-err.out"
rc=$?
if [ "$rc" -ne 1 ] || ! grep -q '^invalid_source$' "$TMP/sir-err.out"; then
    echo "FAIL: --emit=sir invalid source (rc=$rc, err=$(cat "$TMP/sir-err.out"))"
    fail=1
fi

if [ "$fail" = 0 ]; then
    echo "selfhost driver: $checks checks passed"
fi
exit "$fail"
