#!/bin/sh
# Build the self-hosted lexer prototype from its SURU units.
set -e
cd "$(dirname "$0")/.."

SURU="${SURU_BIN:-./build/compiler/suru}"
BUILDDIR="$(mktemp -d /tmp/kilo/suru-selfhost.XXXXXX)"
trap 'rm -rf "$BUILDDIR"' EXIT

cat \
    compiler/selfhost/lexer/token_model.suru \
    compiler/selfhost/lexer/lexer.suru \
    compiler/selfhost/lexer/driver.suru \
    > "$BUILDDIR/selfhost_lexer.suru"

echo "Compiling self-hosted lexer..."
"$SURU" build "$BUILDDIR/selfhost_lexer.suru" -o "$BUILDDIR/selfhost_lexer"

echo "Running self-hosted lexer..."
"$BUILDDIR/selfhost_lexer"
echo "Self-hosted lexer build complete."
