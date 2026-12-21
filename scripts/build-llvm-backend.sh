#!/bin/sh
# Build a native executable through the SURU-written LLVM backend (0.11 D2).
#
# Pipeline (no C front end involved when the input is already SIR):
#   driver --emit=llvm <in> [-O0|-O1]  >  <in>.ll
#   opt -passes=verify <in>.ll
#   llc -relocation-model=pic -filetype=obj <in>.ll -o <in>.o
#   cc <in>.o runtime.a -o <exe>
#
# Usage:
#   scripts/build-llvm-backend.sh <input.suru|input.sir> -o <exe>
#                                  [-O0|-O1] [--ll <out.ll>]
#
# Environment:
#   LLVM_DRIVER            integrated self-hosted driver binary (built from
#                          compiler/selfhost/units.driver.manifest). When unset
#                          the script builds one into its private work dir.
#   LLVM_BIN               LLVM 21 tool directory (default /usr/lib/llvm-21/bin)
#   OPT, LLC, CC           tool overrides (default $LLVM_BIN/opt, $LLVM_BIN/llc,
#                          cc)
#   SURU_RUNTIME_ARCHIVE   runtime archive (default build/runtime/libsuru-runtime.a)
#   SURU_BIN               C bootstrap compiler, used only when LLVM_DRIVER unset
#
# All intermediate files live in a private temp dir; the output path is only
# replaced after every step succeeds (temp file + rename), so a failed build
# never leaves a partial artifact or disturbs an existing one.
set -u
CALLER_PWD="$PWD"
cd "$(dirname "$0")/.."
ROOT="$PWD"
SURU="${SURU_BIN:-./build/compiler/suru}"
LLVM_BIN="${LLVM_BIN:-/usr/lib/llvm-21/bin}"
OPT="${OPT:-$LLVM_BIN/opt}"
LLC="${LLC:-$LLVM_BIN/llc}"
CC="${CC:-cc}"
RT="${SURU_RUNTIME_ARCHIVE:-$ROOT/build/runtime/libsuru-runtime.a}"

abs_path() {
    case "$1" in
        /*) printf '%s\n' "$1" ;;
        *)  printf '%s\n' "$CALLER_PWD/$1" ;;
    esac
}

IN=""; OUT=""; LL=""; LVL=0
while [ $# -gt 0 ]; do
    case "$1" in
        -o) [ $# -ge 2 ] || { echo "build-llvm-backend: -o needs an argument" >&2; exit 2; }
            OUT="$(abs_path "$2")"; shift 2 ;;
        --ll) [ $# -ge 2 ] || { echo "build-llvm-backend: --ll needs an argument" >&2; exit 2; }
            LL="$(abs_path "$2")"; shift 2 ;;
        -O0) LVL=0; shift ;;
        -O1) LVL=1; shift ;;
        -h|--help) sed -n '2,31p' "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
        --) shift; break ;;
        -*) echo "build-llvm-backend: unknown option: $1" >&2; exit 2 ;;
        *) [ -z "$IN" ] || { echo "build-llvm-backend: unexpected argument: $1" >&2; exit 2; }
           IN="$(abs_path "$1")"; shift ;;
    esac
done
[ -n "$IN" ] || { echo "usage: build-llvm-backend.sh <in.suru|in.sir> -o <exe> [-O0|-O1]" >&2; exit 2; }
[ -n "$OUT" ] || { echo "build-llvm-backend: missing -o <exe>" >&2; exit 2; }
[ -f "$IN" ] || { echo "build-llvm-backend: input not found: $IN" >&2; exit 1; }
[ -f "$RT" ] || { echo "build-llvm-backend: runtime archive not found at '$RT'" >&2; exit 1; }
[ -x "$OPT" ] || { echo "build-llvm-backend: opt not found at '$OPT'" >&2; exit 1; }
[ -x "$LLC" ] || { echo "build-llvm-backend: llc not found at '$LLC'" >&2; exit 1; }

WORK="$(mktemp -d "${TMPDIR:-/tmp}/suru-llvm-backend.XXXXXX")"
trap 'rm -rf "$WORK"' EXIT INT TERM

DRIVER="${LLVM_DRIVER:-}"
if [ -z "$DRIVER" ]; then
    if ! SURU_BIN="$SURU" MANIFEST=compiler/selfhost/units.driver.manifest \
            ./scripts/build-selfhost.sh "$WORK/driver" > "$WORK/driver.build.log" 2>&1; then
        echo "build-llvm-backend: failed to build the self-hosted driver" >&2
        cat "$WORK/driver.build.log" >&2
        exit 1
    fi
    DRIVER="$WORK/driver"
fi
[ -x "$DRIVER" ] || { echo "build-llvm-backend: driver not executable: $DRIVER" >&2; exit 1; }

LLFILE="$WORK/out.ll"
"$DRIVER" --emit=llvm "$IN" "-O$LVL" > "$LLFILE" 2> "$WORK/emit.err"
rc=$?
if [ "$rc" -ne 0 ]; then
    echo "build-llvm-backend: LLVM IR emission failed for $IN (exit $rc)" >&2
    cat "$WORK/emit.err" >&2
    exit "$rc"
fi

if ! "$OPT" -passes=verify -disable-output "$LLFILE" 2> "$WORK/opt.err"; then
    echo "build-llvm-backend: emitted LLVM IR failed verification" >&2
    cat "$WORK/opt.err" >&2
    exit 1
fi

if ! "$LLC" -relocation-model=pic -filetype=obj "$LLFILE" -o "$WORK/out.o" 2> "$WORK/llc.err"; then
    echo "build-llvm-backend: llc object emission failed" >&2
    cat "$WORK/llc.err" >&2
    exit 1
fi

if ! "$CC" "$WORK/out.o" "$RT" -o "$WORK/out.exe" 2> "$WORK/cc.err"; then
    echo "build-llvm-backend: link failed" >&2
    cat "$WORK/cc.err" >&2
    exit 1
fi

# Optional LLVM IR artifact, promoted atomically before the executable.
if [ -n "$LL" ]; then
    if ! cp "$LLFILE" "$LL.tmp.$$" 2> /dev/null; then
        echo "build-llvm-backend: cannot write LLVM IR to '$LL'" >&2
        exit 1
    fi
    mv -f "$LL.tmp.$$" "$LL" || { rm -f "$LL.tmp.$$"; echo "build-llvm-backend: cannot promote '$LL'" >&2; exit 1; }
fi

if ! cp "$WORK/out.exe" "$OUT.tmp.$$" 2> /dev/null; then
    echo "build-llvm-backend: cannot write executable to '$OUT'" >&2
    exit 1
fi
chmod +x "$OUT.tmp.$$" 2> /dev/null
mv -f "$OUT.tmp.$$" "$OUT" || { rm -f "$OUT.tmp.$$"; echo "build-llvm-backend: cannot promote '$OUT'" >&2; exit 1; }
exit 0
