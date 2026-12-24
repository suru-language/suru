#!/bin/sh
# Reproduce and run the SURU v0.13.0 regression baseline from its git tag.
set -e
cd "$(dirname "$0")/.."

WORKTREE="$(mktemp -d /tmp/kilo/suru-v0130-baseline.XXXXXX)"
trap 'git worktree remove --force "$WORKTREE"' EXIT

git worktree add "$WORKTREE" v0.13.0 >/dev/null
cd "$WORKTREE"
rm -rf build
cmake -G Ninja -S . -B build >/dev/null
cmake --build build 2>&1 | grep -ciE "warning|error:" | { read n; [ "$n" = 0 ] || { echo "v0.13.0 baseline: $n warnings/errors"; exit 1; }; }
./scripts/build-suru-runtime.sh >/dev/null
cd build
ctest --output-on-failure 2>&1 | tail -3
echo "v0.13.0 baseline: OK"
