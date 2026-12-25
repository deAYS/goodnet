#!/usr/bin/env bash
# Cross-compiles iyi programs for a target iyi ships no compiler for (Linux arm64,
# Intel macOS) into DIR, and writes DIR/link.sh, which links them on the target.
# Usage: scripts/cross-build.sh TARGET DIR PROGRAM...
set -euo pipefail

target=$1
dir=$2
shift 2
mkdir -p "$dir"
: > "$dir/link.sh"
for f in "$@"; do
  n=$(basename "$f" .iyi)
  out=$(iyi build --cross-compile --target "$target" "$f" -o "$dir/$n" 2>&1) || { echo "$out"; exit 1; }
  # The printed link line names this machine's iyi lib directory, which the target
  # lacks and the objects do not need: iyi's runtime is inside each object.
  echo "$out" | grep '^cc ' | sed -E 's# -L[^ ]*/lib/iyi##' >> "$dir/link.sh"
done
echo "$# programs for $target in $dir"
