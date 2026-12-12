#!/usr/bin/env bash
# Fetch tinyasr at the frozen revision (F05) into engines/asr/_deps/tinyasr: sparse checkout of the source only (no
# model blobs, no web/wasm). Verifies the checked-out commit. Usage: scripts/fetch_tinyasr.sh [dest]
set -euo pipefail
REV=70dc7786290e6481693242ab9f296b6e446576e1
here="$(cd "$(dirname "$0")/.." && pwd)"
d="${1:-$here/_deps/tinyasr}"
if [ -f "$d/.bb_rev" ] && [ "$(cat "$d/.bb_rev")" = "$REV" ]; then echo "tinyasr $REV already present"; exit 0; fi
rm -rf "$d"; mkdir -p "$d"; cd "$d"
git init -q
git remote add origin https://github.com/dkaraush/tinyasr
# MSYS/Git-for-Windows bash: run with MSYS_NO_PATHCONV=1 so these patterns are not rewritten as Windows paths
git sparse-checkout set --no-cone '/src/' '/include/' '/Cargo.toml' '/LICENSE' '/README.md'
git fetch -q --depth 1 --filter=blob:none origin "$REV"
git checkout -q FETCH_HEAD
test "$(git rev-parse HEAD)" = "$REV"
test -f Cargo.toml && test -d src || { echo "sparse checkout incomplete (path conversion?)" >&2; exit 1; }
echo "$REV" > .bb_rev
echo "tinyasr $REV fetched into $d"
