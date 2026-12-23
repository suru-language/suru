#!/bin/sh
# LLVM backend compiler self-build gate (0.11 M4).
#
# Builds the integrated self-hosted driver from units.driver.manifest (C
# bootstrap compiler), emits canonical SIR for the deterministic combined
# compiler source, then builds `compiler-new` entirely through the SURU-written
# LLVM backend (driver --emit=llvm -> opt verify -> llc -> cc):
#   - compiler-new's SIR for combined.suru must equal the driver's SIR
#     byte-for-byte;
#   - compiler-new's ast/sem/ir/sir outputs must match the C reference over
#     the shared corpora;
#   - compiler-new --emit=llvm on combined.suru must reproduce the exact .ll it
#     was built from (second-generation fixpoint), and a third-generation
#     compiler linked from that .ll must behave identically.
# Writes provenance to $LLVM_SELF_BUILD_DIR/record.json (default build/backend).
set -u
cd "$(dirname "$0")/.."
ROOT="$(pwd)"
SURU="${SURU_BIN:-./build/compiler/suru}"
SURU_RUNTIME_ARCHIVE="${SURU_RUNTIME_ARCHIVE:-$PWD/build/runtime/libsuru-runtime.a}"
export SURU_RUNTIME_ARCHIVE
C_PARSER="${C_PARSER_BIN:-./build/tests/c_parser_dump}"
C_SEMANTIC="${C_SEMANTIC_BIN:-./build/tests/c_semantic_dump}"
LLVM_BIN="${LLVM_BIN:-/usr/lib/llvm-21/bin}"
OPT="${OPT:-$LLVM_BIN/opt}"
LLC="${LLC:-$LLVM_BIN/llc}"
CC="${CC:-cc}"
RT="${SURU_RUNTIME_ARCHIVE:-./build/runtime/libsuru-runtime.a}"
DIR="${LLVM_SELF_BUILD_DIR:-build/backend}"
mkdir -p "$DIR"
DIR="$(cd "$DIR" && pwd)"
fail=0; checks=0
note() { echo "[llvm-selfbuild] $*"; }
failc() { echo "FAIL: $*" >&2; fail=1; }
norm() { sed -E 's/:[0-9][0-9]*:/:LINE:/' "$1"; }
hash() { sha256sum "$1" 2>/dev/null | awk '{print $1}'; }

# ---- 1. integrated self-hosted driver (C bootstrap) ---------------------
if ! SURU_BIN="$SURU" MANIFEST=compiler/selfhost/units.driver.manifest \
        ./scripts/build-selfhost.sh "$DIR/driver" > "$DIR/driver-build.log" 2>&1; then
    echo "FAIL: self-hosted driver build"; cat "$DIR/driver-build.log"; exit 1
fi
note "driver built"

# ---- 2. deterministic combined compiler source --------------------------
COMBINED="$DIR/combined.suru"
: > "$COMBINED"
seen=" "
while IFS= read -r unit || [ -n "$unit" ]; do
    case "$unit" in ''|'#'*) continue ;; esac
    [ -f "$unit" ] || { echo "FAIL: missing source unit $unit" >&2; exit 1; }
    case "$seen" in *" $unit "*) echo "FAIL: duplicate source unit $unit" >&2; exit 1 ;; esac
    seen="$seen$unit "
    printf 'note{ unit: %s }\n' "$unit" >> "$COMBINED"
    cat "$unit" >> "$COMBINED"
    printf '\n' >> "$COMBINED"
done < compiler/selfhost/units.driver.manifest
note "combined source: $(wc -l < "$COMBINED") lines"

# ---- 3. B0 driver emits canonical SIR for the compiler source -----------
if ! "$DIR/driver" "$COMBINED" --emit=sir -O0 > "$DIR/combined.b0.sir" 2> "$DIR/b0-emit.err"; then
    failc "driver --emit=sir combined.suru ($(head -1 "$DIR/b0-emit.err"))"; exit 1
fi
if ! "$SURU" sir-verify "$DIR/combined.b0.sir" > /dev/null 2>&1; then
    failc "sir-verify combined.b0.sir"; exit 1
fi
note "B0 SIR emitted ($(wc -l < "$DIR/combined.b0.sir") lines)"

# ---- 4. build compiler-new through the SURU-written LLVM backend --------
if ! LLVM_DRIVER="$DIR/driver" ./scripts/build-llvm-backend.sh \
        "$DIR/combined.b0.sir" -o "$DIR/compiler-new" -O0 \
        --ll "$DIR/combined.ll" > "$DIR/llvm-build.log" 2>&1; then
    echo "FAIL: LLVM backend self-build"; cat "$DIR/llvm-build.log"; exit 1
fi
note "compiler-new built through LLVM backend"

# ---- 5. compiler-new reproduces reference SIR for the compiler source ---
"$DIR/compiler-new" "$COMBINED" --emit=sir -O0 > "$DIR/combined.gen1.sir" 2> "$DIR/gen1-sir.err"
rc=$?
checks=$((checks + 1))
if [ "$rc" -ne 0 ] || [ -s "$DIR/gen1-sir.err" ]; then
    failc "compiler-new --emit=sir combined.suru (rc=$rc: $(head -1 "$DIR/gen1-sir.err"))"
elif ! cmp -s "$DIR/combined.b0.sir" "$DIR/combined.gen1.sir"; then
    failc "compiler-new SIR differs from reference SIR on combined.suru"
    diff "$DIR/combined.b0.sir" "$DIR/combined.gen1.sir" | head -10 >&2
else
    note "ok: compiler-new reproduces reference SIR on combined.suru"
fi

# ---- 6. compiler-new driver differential modes on the corpora -----------
# ast vs c_parser_dump
P_FIX="$(grep -v '^[[:space:]]*$' tests/selfhost/parser_corpus.txt | tr '\n' ' ')"
: > "$DIR/ast.new"
for f in $P_FIX; do "$DIR/compiler-new" "$f" --emit=ast >> "$DIR/ast.new" 2>/dev/null; done
$C_PARSER $P_FIX > "$DIR/ast.ref" 2>/dev/null
checks=$((checks + 1))
if ! cmp -s "$DIR/ast.new" "$DIR/ast.ref"; then
    failc "--emit=ast differs from c_parser_dump"
    diff "$DIR/ast.new" "$DIR/ast.ref" | head -10 >&2
else
    note "ok: --emit=ast matches c_parser_dump"
fi

# sem vs c_semantic_dump
S_FIX="$(grep -v '^[[:space:]]*$' tests/selfhost/semantic_corpus.txt | tr '\n' ' ')"
: > "$DIR/sem.new"
for f in $S_FIX; do "$DIR/compiler-new" "$f" --emit=sem >> "$DIR/sem.new" 2>/dev/null; done
$C_SEMANTIC $S_FIX > "$DIR/sem.ref" 2>/dev/null
checks=$((checks + 1))
if ! cmp -s "$DIR/sem.new" "$DIR/sem.ref"; then
    failc "--emit=sem differs from c_semantic_dump"
    diff "$DIR/sem.new" "$DIR/sem.ref" | head -10 >&2
else
    note "ok: --emit=sem matches c_semantic_dump"
fi

# ir vs suru ir
: > "$DIR/ir.new"; : > "$DIR/ir.ref"
while IFS= read -r f; do
    [ -n "$f" ] || continue
    "$DIR/compiler-new" "$f" --emit=ir >> "$DIR/ir.new" 2>/dev/null
    "$SURU" ir "$f" >> "$DIR/ir.ref" 2>/dev/null
done < tests/selfhost/ir_corpus.txt
checks=$((checks + 1))
if ! cmp -s "$DIR/ir.new" "$DIR/ir.ref"; then
    failc "--emit=ir differs from suru ir"
    diff "$DIR/ir.new" "$DIR/ir.ref" | head -10 >&2
else
    note "ok: --emit=ir matches suru ir"
fi

# sir vs driver over the corpus
: > "$DIR/sir.new"; : > "$DIR/sir.ref"
while IFS= read -r f; do
    [ -n "$f" ] || continue
    "$DIR/compiler-new" "$f" --emit=sir >> "$DIR/sir.new" 2>/dev/null
    "$DIR/driver" "$f" --emit=sir >> "$DIR/sir.ref" 2>/dev/null
done < tests/selfhost/ir_corpus.txt
checks=$((checks + 1))
if ! cmp -s "$DIR/sir.new" "$DIR/sir.ref"; then
    failc "--emit=sir differs from reference driver on corpus"
    diff "$DIR/sir.new" "$DIR/sir.ref" | head -10 >&2
else
    note "ok: --emit=sir matches reference driver on corpus"
fi

# ---- 7. second-generation LLVM fixpoint --------------------------------
if [ "${LLVM_SELF_BUILD_GEN2:-1}" = "1" ]; then
    "$DIR/compiler-new" "$COMBINED" --emit=llvm -O0 > "$DIR/combined.gen2.ll" 2> "$DIR/gen2-emit.err"
    rc=$?
    checks=$((checks + 1))
    if [ "$rc" -ne 0 ] || [ -s "$DIR/gen2-emit.err" ]; then
        failc "compiler-new --emit=llvm combined.suru (rc=$rc: $(head -1 "$DIR/gen2-emit.err"))"
    elif ! cmp -s "$DIR/combined.ll" "$DIR/combined.gen2.ll"; then
        failc "compiler-new .ll differs from the .ll it was built from (fixpoint broken)"
        diff "$DIR/combined.ll" "$DIR/combined.gen2.ll" | head -10 >&2
    else
        note "ok: second-generation LLVM emit is byte-identical (fixpoint)"
    fi
    # third-generation compiler linked from the reproduced .ll
    if [ "$fail" = 0 ]; then
        if "$OPT" -passes=verify -disable-output "$DIR/combined.gen2.ll" 2>/dev/null &&
           "$LLC" -relocation-model=pic -filetype=obj "$DIR/combined.gen2.ll" -o "$DIR/combined.gen2.o" 2>/dev/null &&
           "$CC" "$DIR/combined.gen2.o" "$RT" -o "$DIR/compiler-new-2" 2>/dev/null; then
            "$DIR/compiler-new-2" examples/hello.suru --emit=sir > "$DIR/hello.gen3.sir" 2>/dev/null
            "$DIR/compiler-new" examples/hello.suru --emit=sir > "$DIR/hello.gen1.sir" 2>/dev/null
            checks=$((checks + 1))
            if ! cmp -s "$DIR/hello.gen1.sir" "$DIR/hello.gen3.sir"; then
                failc "third-generation compiler output differs"
            else
                note "ok: third-generation compiler matches"
            fi
        else
            failc "third-generation compiler link failed"
        fi
    fi
else
    note "skipping second-generation fixpoint (LLVM_SELF_BUILD_GEN2=0)"
fi

# ---- 8. runner leak check ------------------------------------------------
checks=$((checks + 1))
if ! SURU_RUNTIME_LEAK_CHECK=1 "$DIR/compiler-new" examples/hello.suru --emit=ast > /dev/null 2> "$DIR/leak.err"; then
    failc "compiler-new leak check failed: $(head -1 "$DIR/leak.err")"
elif [ -s "$DIR/leak.err" ]; then
    failc "compiler-new printed diagnostics: $(head -1 "$DIR/leak.err")"
else
    note "ok: compiler-new leak-free"
fi

# ---- 9. provenance record ------------------------------------------------
llvm_ver() {
    for c in llvm-config llvm-config-21 llvm-config-20; do
        if command -v "$c" >/dev/null 2>&1; then "$c" --version 2>/dev/null && return 0; fi
    done
    echo "n/a"
}
{
    echo "{"
    echo "  \"suru_revision\": \"$(git describe --always --dirty 2>/dev/null || echo unknown)\","
    echo "  \"baseline_compiler\": \"$("$SURU" version 2>/dev/null || echo unknown)\","
    echo "  \"backend\": \"SURU-written LLVM IR backend (compiler/selfhost/backend/llvm)\","
    echo "  \"os\": \"$(uname -s -m)\","
    echo "  \"c_compiler\": \"$(cc --version 2>/dev/null | head -1)\","
    echo "  \"llvm\": \"$(llvm_ver)\","
    echo "  \"linker\": \"$(ld --version 2>/dev/null | head -1)\","
    echo "  \"source_manifest\": \"compiler/selfhost/units.driver.manifest\","
    echo "  \"source_manifest_sha256\": \"$(hash "$COMBINED")\","
    echo "  \"stage_handoff\": \"driver --emit=sir emits combined SIR; compiler-new built from that SIR via driver --emit=llvm -> opt verify -> llc -> cc (no C front end); compiler-new reproduces reference SIR and .ll\","
    echo "  \"combined_source_sha256\": \"$(hash "$COMBINED")\","
    echo "  \"combined_b0_sir_sha256\": \"$(hash "$DIR/combined.b0.sir")\","
    echo "  \"combined_ll_sha256\": \"$(hash "$DIR/combined.ll")\","
    echo "  \"compiler_new_sha256\": \"$(hash "$DIR/compiler-new")\","
    echo "  \"combined_gen2_ll_sha256\": \"$(hash "$DIR/combined.gen2.ll")\","
    echo "  \"test_results\": \"reproducible SIR + driver differential (ast/sem/ir/sir) + LLVM fixpoint + leak-free\""
    echo "}"
} > "$DIR/record.json"
note "record written: $DIR/record.json"

if [ "$fail" = 0 ]; then
    note "llvm self-build: $checks checks passed"
fi
exit "$fail"
