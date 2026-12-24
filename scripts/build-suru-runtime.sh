#!/bin/sh
# Build the SURU-written runtime archive (0.13).
#
# Pipeline (no C front end for the SURU runtime units; the C reference core
# and the ABI bridge are layered C):
#   runtime/suru/units.manifest -> deterministic concatenation
#   driver --emit=llvm-lib <combined.suru> -O0  > runtime.ll
#   opt -passes=verify runtime.ll
#   llc -relocation-model=pic -filetype=obj runtime.ll -o runtime.o
#   cc -c (mixed) suru_runtime.c runtime_platform.c runtime_bridge.c
#   ar rcsD libsuru-runtime-mixed.a runtime.o core.o platform.o bridge.o
#
# The driver is built against the C-only reference archive (never the mixed
# archive), so this step has no bootstrap cycle. The resulting mixed archive
# defines the same public suru_* ABI as the C-only archive; the migrated
# symbols dispatch through runtime_bridge.c to the SURU implementations
# (suru_rt_* LLVM symbols).
#
# Usage:
#   scripts/build-suru-runtime.sh [--out <archive>] [--ll <runtime.ll>]
#                                 [-O0|-O1] [--c-only] [--sanitize-c]
#
# Environment:
#   SURU_BIN               C bootstrap compiler (used to build the driver)
#   LLVM_DRIVER            integrated self-hosted driver binary (built with
#                          the C-only runtime if unset)
#   LLVM_BIN               LLVM 21 tool directory (default /usr/lib/llvm-21/bin)
#   OPT, LLC, CC, AR       tool overrides
#   SURU_RUNTIME_ARCHIVE   C-only runtime archive used for the driver
#                          (default build/runtime/libsuru-runtime.a)
#   SURU_RUNTIME_MIXED_OUT output archive (default build/runtime/libsuru-runtime-mixed.a)
set -u
CALLER_PWD="$PWD"
cd "$(dirname "$0")/.."
ROOT="$PWD"
SURU="${SURU_BIN:-./build/compiler/suru}"
LLVM_BIN="${LLVM_BIN:-/usr/lib/llvm-21/bin}"
OPT="${OPT:-$LLVM_BIN/opt}"
LLC="${LLC:-$LLVM_BIN/llc}"
CC="${CC:-cc}"
AR="${AR:-ar}"
RT_C="${SURU_RUNTIME_ARCHIVE:-$ROOT/build/runtime/libsuru-runtime.a}"
OUT="${SURU_RUNTIME_MIXED_OUT:-$ROOT/build/runtime/libsuru-runtime-mixed.a}"
LLOUT=""
LVL=0
C_ONLY=0
SANITIZE_C=0

abs_path() {
    case "$1" in
        /*) printf '%s\n' "$1" ;;
        *)  printf '%s\n' "$CALLER_PWD/$1" ;;
    esac
}

while [ $# -gt 0 ]; do
    case "$1" in
        --out) [ $# -ge 2 ] || { echo "build-suru-runtime: --out needs an argument" >&2; exit 2; }
               OUT="$(abs_path "$2")"; shift 2 ;;
        --ll)  [ $# -ge 2 ] || { echo "build-suru-runtime: --ll needs an argument" >&2; exit 2; }
               LLOUT="$(abs_path "$2")"; shift 2 ;;
        -O0) LVL=0; shift ;;
        -O1) LVL=1; shift ;;
        --c-only) C_ONLY=1; shift ;;
        --sanitize-c) SANITIZE_C=1; shift ;;
        -h|--help) sed -n '2,33p' "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
        --) shift; break ;;
        -*) echo "build-suru-runtime: unknown option: $1" >&2; exit 2 ;;
        *) echo "build-suru-runtime: unexpected argument: $1" >&2; exit 2 ;;
    esac
done

[ -f "$RT_C" ] || { echo "build-suru-runtime: C reference archive not found at '$RT_C'" >&2; exit 1; }
[ -x "$OPT" ] || { echo "build-suru-runtime: opt not found at '$OPT'" >&2; exit 1; }
[ -x "$LLC" ] || { echo "build-suru-runtime: llc not found at '$LLC'" >&2; exit 1; }
command -v "$CC" > /dev/null 2>&1 || { echo "build-suru-runtime: cc not found: $CC" >&2; exit 1; }
command -v "$AR" > /dev/null 2>&1 || { echo "build-suru-runtime: ar not found: $AR" >&2; exit 1; }
[ -f runtime/suru/units.manifest ] || { echo "build-suru-runtime: missing runtime/suru/units.manifest" >&2; exit 1; }

WORK="$(mktemp -d "${TMPDIR:-/tmp}/suru-runtime-build.XXXXXX")"
trap 'rm -rf "$WORK"' EXIT INT TERM

# ---- deterministic manifest concatenation --------------------------------
COMBINED="$WORK/runtime.suru"
: > "$COMBINED"
seen=" "
while IFS= read -r unit || [ -n "$unit" ]; do
    case "$unit" in ''|'#'*) continue ;; esac
    case "$unit" in /*|../*|*/../*) echo "build-suru-runtime: invalid unit path: $unit" >&2; exit 1 ;; esac
    [ -f "$unit" ] || { echo "build-suru-runtime: missing source unit: $unit" >&2; exit 1; }
    case "$seen" in *" $unit "*) echo "build-suru-runtime: duplicate source unit: $unit" >&2; exit 1 ;; esac
    seen="$seen$unit "
    printf 'note{ unit: %s }\n' "$unit" >> "$COMBINED"
    cat "$unit" >> "$COMBINED"
    printf '\n' >> "$COMBINED"
done < runtime/suru/units.manifest

SECOND="$WORK/runtime2.suru"
: > "$SECOND"
while IFS= read -r unit || [ -n "$unit" ]; do
    case "$unit" in ''|'#'*) continue ;; esac
    printf 'note{ unit: %s }\n' "$unit" >> "$SECOND"
    cat "$unit" >> "$SECOND"
    printf '\n' >> "$SECOND"
done < runtime/suru/units.manifest
cmp -s "$COMBINED" "$SECOND" || { echo "build-suru-runtime: combined source is not reproducible" >&2; exit 1; }

# ---- driver (built against the C-only reference archive) -----------------
DRIVER="${LLVM_DRIVER:-}"
if [ -z "$DRIVER" ]; then
    if ! SURU_BIN="$SURU" SURU_RUNTIME_ARCHIVE="$RT_C" \
            MANIFEST=compiler/selfhost/units.driver.manifest \
            ./scripts/build-selfhost.sh "$WORK/driver" > "$WORK/driver.build.log" 2>&1; then
        echo "build-suru-runtime: failed to build the self-hosted driver" >&2
        cat "$WORK/driver.build.log" >&2
        exit 1
    fi
    DRIVER="$WORK/driver"
fi
[ -x "$DRIVER" ] || { echo "build-suru-runtime: driver not executable: $DRIVER" >&2; exit 1; }
DRIVER="$(abs_path "$DRIVER")"

# ---- C objects (layered reference core + bridge + platform) --------------
CFLAGS="-std=c11 -Wall -Wextra -Wpedantic -Iruntime"
SANFLAGS=""
if [ "$SANITIZE_C" = 1 ]; then
    SANFLAGS="-fsanitize=address,undefined -fno-omit-frame-pointer -g"
fi
MIXDEF=""
if [ "$C_ONLY" = 0 ]; then MIXDEF="-DSURU_RUNTIME_USE_SURU"; fi

for src in suru_runtime runtime_platform runtime_bridge; do
    if ! $CC -c $CFLAGS $SANFLAGS $MIXDEF "runtime/$src.c" -o "$WORK/$src.o" 2> "$WORK/cc.err"; then
        echo "build-suru-runtime: C compile failed for runtime/$src.c" >&2
        cat "$WORK/cc.err" >&2
        exit 1
    fi
done

# ---- SURU runtime units -> LLVM library object ---------------------------
if [ "$C_ONLY" = 0 ]; then
    LLFILE="$WORK/runtime.ll"
    # Run from the scratch dir with a fixed relative input name so the emitted
    # LLVM source filename (diagnostic file string) is deterministic and does
    # not embed the random WORK directory.
    ( cd "$WORK" && "$DRIVER" --emit=llvm-lib runtime.suru "-O$LVL" > "$LLFILE" 2> "$WORK/emit.err" )
    rc=$?
    if [ "$rc" -ne 0 ]; then
        echo "build-suru-runtime: SURU runtime LLVM emission failed (exit $rc)" >&2
        cat "$WORK/emit.err" >&2
        exit "$rc"
    fi
    if grep -qE '^define .*@main\(' "$LLFILE" || grep -q '@_suru_entry' "$LLFILE"; then
        echo "build-suru-runtime: library emission must not define main/_suru_entry" >&2
        exit 1
    fi
    if ! "$OPT" -passes=verify -disable-output "$LLFILE" 2> "$WORK/opt.err"; then
        echo "build-suru-runtime: emitted LLVM IR failed verification" >&2
        cat "$WORK/opt.err" >&2
        exit 1
    fi
    if ! "$LLC" -relocation-model=pic -filetype=obj "$LLFILE" -o "$WORK/runtime_suru.o" 2> "$WORK/llc.err"; then
        echo "build-suru-runtime: llc object emission failed" >&2
        cat "$WORK/llc.err" >&2
        exit 1
    fi

    # Expected internal SURU implementations (bridge targets).
    expected_rt="suru_rt_digit_text suru_rt_text_digits_low_first suru_rt_text_digits_negative suru_rt_text_of_int suru_rt_text_of_bool suru_rt_text_join suru_rt_text_at suru_rt_set_union_int suru_rt_set_union_bool suru_rt_set_union_text suru_rt_set_intersection_int suru_rt_set_intersection_bool suru_rt_set_intersection_text suru_rt_set_difference_int suru_rt_set_difference_bool suru_rt_set_difference_text suru_rt_set_sorted_int suru_rt_set_sorted_bool"
    nm -g --defined-only -P "$WORK/runtime_suru.o" | awk '$2=="T"{print $1}' | sort -u > "$WORK/rt.defined"
    for sym in $expected_rt; do
        grep -qx "$sym" "$WORK/rt.defined" || {
            echo "build-suru-runtime: SURU object missing expected symbol '$sym'" >&2; exit 1; }
    done

    # Undefined symbols in the SURU object must be documented runtime ABI
    # primitives (or libc strcmp from the backend header, unused). No public
    # migrated symbol may be called (bridge -> SURU -> bridge recursion).
    nm -u "$WORK/runtime_suru.o" | awk '{print $NF}' | sed 's/^_//' | sort -u > "$WORK/rt.undef"
    while IFS= read -r usym; do
        [ -n "$usym" ] || continue
        case "$usym" in
            suru_retain|suru_release|suru_prepare_mutation) ;;
            suru_text_from_cstr|suru_text_gather|suru_text_byte_length|suru_text_char_at_byte|suru_text_advance|suru_list_length|suru_list_text|suru_list_at_text|suru_list_append_text) ;;
            suru_list_int|suru_list_bool|suru_list_append_int|suru_list_append_bool|suru_list_at_int|suru_list_replace_int) ;;
            suru_set_empty|suru_set_length|suru_set_at_int|suru_set_at_bool|suru_set_at_text) ;;
            suru_set_add_int|suru_set_add_bool|suru_set_add_text) ;;
            suru_set_contains_int|suru_set_contains_bool|suru_set_contains_text) ;;
            strcmp) ;;
            *) echo "build-suru-runtime: undocumented undefined symbol '$usym' in SURU runtime object" >&2; exit 1 ;;
        esac
    done < "$WORK/rt.undef"
fi

# ---- archive (atomic temp + rename) --------------------------------------
mkdir -p "$(dirname "$OUT")"
ARCHIVE_TMP="$WORK/mixed.a"
if [ "$C_ONLY" = 0 ]; then
    "$AR" rcsD "$ARCHIVE_TMP" "$WORK/runtime_suru.o" "$WORK/suru_runtime.o" "$WORK/runtime_platform.o" "$WORK/runtime_bridge.o" || { echo "build-suru-runtime: ar failed" >&2; exit 1; }
else
    "$AR" rcsD "$ARCHIVE_TMP" "$WORK/suru_runtime.o" "$WORK/runtime_platform.o" "$WORK/runtime_bridge.o" || { echo "build-suru-runtime: ar failed" >&2; exit 1; }
fi

# ---- ABI gate: same public suru_* symbol set as the C archive ----
# suru_rt_* are internal SURU implementations reached only through the bridge;
# the public ABI is suru_* excluding the suru_rt_* namespace.
nm -g --defined-only -P "$RT_C" | awk '$2=="T" && $1 ~ /^suru_/ && $1 !~ /^suru_rt_/ && $1 !~ /^suru_ref_/{print $1}' | sort -u > "$WORK/abi.c"
nm -g --defined-only -P "$ARCHIVE_TMP" | awk '$2=="T" && $1 ~ /^suru_/ && $1 !~ /^suru_rt_/ && $1 !~ /^suru_ref_/{print $1}' | sort -u > "$WORK/abi.mixed"
if ! cmp -s "$WORK/abi.c" "$WORK/abi.mixed"; then
    echo "build-suru-runtime: public suru_* symbol set differs from the C reference archive" >&2
    diff "$WORK/abi.c" "$WORK/abi.mixed" >&2
    exit 1
fi

if [ -n "$LLOUT" ]; then
    cp "$LLFILE" "$LLOUT.tmp.$$" && mv -f "$LLOUT.tmp.$$" "$LLOUT" || { rm -f "$LLOUT.tmp.$$"; echo "build-suru-runtime: cannot write '$LLOUT'" >&2; exit 1; }
fi
cp "$ARCHIVE_TMP" "$OUT.tmp.$$" && mv -f "$OUT.tmp.$$" "$OUT" || { rm -f "$OUT.tmp.$$"; echo "build-suru-runtime: cannot promote '$OUT'" >&2; exit 1; }

if [ "$C_ONLY" = 0 ]; then
    n_rt=$(wc -l < "$WORK/rt.defined")
    echo "build-suru-runtime: $OUT ($n_rt SURU symbols, $(wc -l < "$WORK/abi.mixed") public suru_* symbols)"
else
    echo "build-suru-runtime: $OUT (C-only; $(wc -l < "$WORK/abi.mixed") public suru_* symbols)"
fi
exit 0
