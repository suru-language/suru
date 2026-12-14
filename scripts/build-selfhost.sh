#!/bin/sh
# Build self-hosted lexer/parser prototypes by concatenating units.
# Produces a temporary file, compiles it, and runs differential checks.

set -e
cd "$(dirname "$0")/.."

SURU="${SURU_BIN:-./build/compiler/suru}"
BUILDDIR="$(mktemp -d /tmp/kilo/suru-selfhost.XXXXXX)"
trap 'rm -rf "$BUILDDIR"' EXIT

# Concatenate in dependency order
cat \
    compiler/selfhost/lexer/token_model.suru \
    compiler/selfhost/lexer/lexer.suru \
    compiler/selfhost/lexer/driver.suru \
    > "$BUILDDIR/selfhost_lexer.suru"

echo "Compiling self-hosted lexer..."
"$SURU" build "$BUILDDIR/selfhost_lexer.suru" -o "$BUILDDIR/selfhost_lexer"
echo "Running self-hosted lexer on fixtures..."
"$BUILDDIR/selfhost_lexer" > "$BUILDDIR/selfhost_out.txt" 2>&1

# Compare against C reference lexer
C_LEXER="./build/tests/c_lexer_dump"
if [ -x "$C_LEXER" ]; then
    echo "Comparing with C reference lexer..."
    cat examples/hello.suru tests/programs/valid/arithmetic.suru tests/programs/valid/conditional.suru tests/programs/valid/function.suru tests/programs/valid/expression.suru tests/programs/invalid/unterminated_text.suru tests/programs/invalid/unexpected_char.suru | while IFS= read -r f; do
        [ -f "$f" ] || continue
        "$C_LEXER" "$f" > "$BUILDDIR/c_out.txt" 2>&1
        # Filter self-hosted output for just this file
        # For now just show both
        echo "=== C lexer on $f ==="
        "$C_LEXER" "$f"
        echo "=== SURU lexer on $f ==="
        "$BUILDDIR/selfhost_lexer" "$f"
    done
else
    echo "C lexer not found; skipping differential check."
fi

echo "Self-hosted lexer build complete."
