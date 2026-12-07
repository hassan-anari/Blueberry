#!/usr/bin/env bash
# Install the pinned MSYS2 UCRT64 toolchain from tools/ci/msys2-ucrt64.lock (PF-03). Owner: A-CORE.
# Usage (MSYS2 shell): tools/ci/msys2_install_locked.sh <lock> <cache_dir>
set -euo pipefail
lock=$1; cache=$2
mkdir -p "$cache"
files=()
while read -r f sha bytes; do
  [[ -z "$f" || "$f" == \#* ]] && continue
  p="$cache/$f"
  if [[ ! -f "$p" ]] || ! echo "$sha  $p" | sha256sum -c --status; then
    curl -fsSL --retry 3 -o "$p.part" "https://repo.msys2.org/mingw/ucrt64/$f"
    mv "$p.part" "$p"
  fi
  echo "$sha  $p" | sha256sum -c --quiet || { echo "SHA-256 mismatch for $f"; exit 1; }
  test "$(stat -c %s "$p")" = "$bytes" || { echo "size mismatch for $f"; exit 1; }
  files+=("$p")
done < "$lock"
echo "verified ${#files[@]} pinned packages"
pacman -U --noconfirm --needed "${files[@]}"
# every installed mingw-w64-ucrt package must be exactly a locked version (no dependency pulled from the live repo)
fail=0
while read -r name ver; do
  if ! grep -q "^${name}-${ver}-any.pkg.tar" "$lock"; then echo "UNLOCKED installed package: $name $ver"; fail=1; fi
done < <(pacman -Q | grep '^mingw-w64-ucrt-x86_64-')
test $fail = 0
echo "toolchain matches lock"
