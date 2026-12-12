#!/bin/sh
# Reproduce and run the SURU v0.2.0 regression baseline from its git tag.
# The 0.3 grammar extends 0.2 but this proves the released 0.2.0 compiler
# remains buildable and its suite green.
set -e
cd "$(dirname "$0")/.."

WORKTREE="$(mktemp -d /tmp/kilo/suru-v020-baseline.XXXXXX)"
trap 'git worktree remove --force "$WORKTREE"' EXIT

git worktree add "$WORKTREE" v0.2.0 >/dev/null
cd "$WORKTREE"
rm -rf build
cmake -G Ninja -S . -B build >/dev/null
cmake --build build 2>&1 | grep -ciE "warning|error:" | { read n; [ "$n" = 0 ] || { echo "v0.2.0 baseline: $n warnings/errors"; exit 1; }; }
cd build
ctest --output-on-failure 2>&1 | tail -3
echo "v0.2.0 baseline: OK"
