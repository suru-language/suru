#!/bin/sh
# SURU runtime inventory gate (0.20).
#
# Verifies that docs/runtime/runtime-inventory-0.20.md:
#   - lists every public symbol declared in runtime/suru_runtime.h exactly once;
#   - matches the C-only archive's exported suru_* symbols;
#   - has internally consistent migrated/owner markings;
# and that the SURU runtime units under runtime/suru/ contain functions only
# (no top-level statements or globals) and use only allowed builtins.
set -u
cd "$(dirname "$0")/.."
ROOT="$PWD"
DOC="docs/runtime/runtime-inventory-0.20.md"
HDR="runtime/suru_runtime.h"
RT="${SURU_RUNTIME_ARCHIVE:-$ROOT/build/runtime/libsuru-runtime.a}"
TMP="$(mktemp -d /tmp/kilo/suru-rt-inventory.XXXXXX)"
trap 'rm -rf "$TMP"' EXIT
fail=0; checks=0
failc() { echo "FAIL: $*" >&2; fail=1; }

# ---- header symbols ------------------------------------------------------
grep -oE '\bsuru_[a-z0-9_]+' "$HDR" | sort -u > "$TMP/hdr.syms"
# ---- doc table symbols (first column of public API table rows) ----------
awk -F'|' '/^## Public API/ { inpub=1; next } /^## / { inpub=0 }
    inpub && /^\| `/ { gsub(/^[ \t]*`|`[ \t]*$/, "", $2); if ($2 ~ /^suru_/) print $2 }' \
    "$DOC" | sort > "$TMP/doc.all"
sort -u "$TMP/doc.all" > "$TMP/doc.syms"
dups=$(uniq -d "$TMP/doc.all")
[ -z "$dups" ] || failc "duplicate inventory entries: $dups"
checks=$((checks + 1))
if ! cmp -s "$TMP/hdr.syms" "$TMP/doc.syms"; then
    failc "inventory symbols differ from $HDR"
    diff "$TMP/hdr.syms" "$TMP/doc.syms" >&2
fi

# ---- archive symbols -----------------------------------------------------
if [ -f "$RT" ]; then
    nm -g --defined-only -P "$RT" | awk '$2=="T" && $1 ~ /^suru_/ && $1 !~ /^suru_rt_/ && $1 !~ /^suru_ref_/{print $1}' \
        | sort -u > "$TMP/arch.syms"
    checks=$((checks + 1))
    if ! cmp -s "$TMP/hdr.syms" "$TMP/arch.syms"; then
        failc "public symbols in $RT differ from $HDR"
        diff "$TMP/hdr.syms" "$TMP/arch.syms" >&2
    fi
else
    echo "FAIL: runtime archive not found at $RT" >&2; fail=1
fi

# ---- mig MISMATCH: every 'migrated' row must be bridge -> SURU -----------
bad_mig=$(awk -F'|' '/^\| `/ {
    owner=$4; mig=$6;
    gsub(/^[ \t]+|[ \t]+$/, "", owner);
    gsub(/^[ \t]+|[ \t]+$/, "", mig);
    if (mig == "migrated" && owner != "bridge -> SURU") print $2
    if (mig != "migrated" && owner == "bridge -> SURU") print $2
}' "$DOC")
[ -z "$bad_mig" ] || failc "inconsistent owner/migration markings: $bad_mig"
checks=$((checks + 1))

# expected migrated set (0.13, D3 + D9/D9a)
printf '%s\n' suru_text_join suru_text_of_int suru_text_of_bool suru_text_at \
    suru_set_union suru_set_intersection suru_set_difference suru_set_sorted | sort > "$TMP/exp.mig"
awk -F'|' '/^\| `/ { mig=$6; gsub(/^[ \t]+|[ \t]+$/, "", mig); if (mig == "migrated") { gsub(/^[ \t]*`|`[ \t]*$/, "", $2); print $2 } }' \
    "$DOC" | sort > "$TMP/doc.mig"
checks=$((checks + 1))
if ! cmp -s "$TMP/exp.mig" "$TMP/doc.mig"; then
    failc "migrated set differs from the documented D3 initial set"
    diff "$TMP/exp.mig" "$TMP/doc.mig" >&2
fi

# ---- SURU runtime units: functions only, allowed builtins ----------------
UNITS="$(grep -v '^[[:space:]]*\(#\|$\)' runtime/suru/units.manifest)"
[ -n "$UNITS" ] || { failc "empty runtime/suru/units.manifest"; UNITS=""; }
top_bad=""
for u in $UNITS; do
    [ -f "$u" ] || { failc "missing runtime unit $u"; continue; }
    # Top-level statements/globals would appear before any 'weave' at column 0.
    in_fn=0
    lineno=0
    while IFS= read -r line || [ -n "$line" ]; do
        lineno=$((lineno + 1))
        case "$line" in
            weave\ *) in_fn=1 ;;
            finish\ weave*) in_fn=0 ;;
            vary\ *|hold\ *|set\ *|show\ *|invoke\ *|give\ *|repeat\ *|choose*|when\ *|otherwise*|note\{*)
                if [ "$in_fn" = 0 ]; then
                    case "$line" in
                        note\{*) :
                            ;;
                        *) top_bad="$top_bad $u:$lineno" ;;
                    esac
                fi ;;
        esac
    done < "$u"
    badb=$(grep -hoE '\binvoke [a-zA-Z_][a-zA-Z0-9_]*' "$u" | awk '{print $2}' | sort -u | \
        grep -vE '^(suru_rt_[a-z0-9_]+|add|append|contains|gather|length|replace|rt_digit_text)$' || true)
    [ -z "$badb" ] || failc "disallowed builtin/call in $u: $badb"
done
[ -z "$top_bad" ] || failc "top-level statements in SURU runtime units:$top_bad"
checks=$((checks + 1))

# no migrated public symbol may be called from SURU units
pub_bad=$(grep -hoE '\b(suru_text_of_int|suru_text_of_bool|suru_text_join|suru_text_at|suru_set_union|suru_set_intersection|suru_set_difference|suru_set_sorted)\b' $UNITS 2>/dev/null || true)
[ -z "$pub_bad" ] || failc "SURU runtime unit calls a migrated public symbol: $pub_bad"
checks=$((checks + 1))

if [ "$fail" = 0 ]; then
    echo "runtime inventory: $checks checks passed"
fi
exit "$fail"
