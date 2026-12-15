#!/bin/sh
# Build the self-hosted compiler prototypes from the source-unit manifest.
#
# The manifest (compiler/selfhost/units.manifest) lists .suru units in
# compilation order. This script validates every entry, rejects duplicate
# top-level `weave` declarations, concatenates deterministically, and compiles
# the result with the current SURU compiler.
#
# Usage: scripts/build-selfhost.sh [output-binary]
set -e
cd "$(dirname "$0")/.."

SURU="${SURU_BIN:-./build/compiler/suru}"
MANIFEST="${MANIFEST:-compiler/selfhost/units.manifest}"
OUT="${1:-/tmp/kilo/selfhost_frontend}"
WORK="$(mktemp -d /tmp/kilo/suru-selfhost.XXXXXX)"
trap 'rm -rf "$WORK"' EXIT
COMBINED="$WORK/combined.suru"
: > "$COMBINED"

[ -f "$MANIFEST" ] || { echo "missing manifest: $MANIFEST" >&2; exit 1; }

seen_paths=" "
while IFS= read -r unit || [ -n "$unit" ]; do
    case "$unit" in
        ''|'#'*) continue ;;
    esac
    case "$unit" in
        /*|../*|*/../*) echo "invalid unit path: $unit" >&2; exit 1 ;;
    esac
    [ -f "$unit" ] || { echo "missing source unit: $unit" >&2; exit 1; }
    case "$seen_paths" in
        *" $unit "*) echo "duplicate source unit: $unit" >&2; exit 1 ;;
    esac
    seen_paths="$seen_paths$unit "
    printf 'note{ unit: %s }\n' "$unit" >> "$COMBINED"
    cat "$unit" >> "$COMBINED"
    printf '\n' >> "$COMBINED"
done < "$MANIFEST"

# Reject duplicate top-level function declarations.
dups="$(grep -hoE '^weave [A-Za-z_][A-Za-z0-9_]*' "$COMBINED" \
        | sort | uniq -d)"
[ -z "$dups" ] || { echo "duplicate top-level declarations:" >&2; echo "$dups" >&2; exit 1; }

# Reproducibility: a second concatenation must be byte-identical.
SECOND="$WORK/combined2.suru"
: > "$SECOND"
while IFS= read -r unit || [ -n "$unit" ]; do
    case "$unit" in
        ''|'#'*) continue ;;
    esac
    printf 'note{ unit: %s }\n' "$unit" >> "$SECOND"
    cat "$unit" >> "$SECOND"
    printf '\n' >> "$SECOND"
done < "$MANIFEST"
cmp -s "$COMBINED" "$SECOND" || { echo "combined source is not reproducible" >&2; exit 1; }

"$SURU" build "$COMBINED" -o "$OUT"
echo "$OUT"
