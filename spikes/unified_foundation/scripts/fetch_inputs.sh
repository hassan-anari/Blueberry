#!/usr/bin/env bash
# Extracts the frozen PR source trees listed in inputs.lock into spikes/unified_foundation/_inputs/<name>/.
# Requires the commits to be fetchable from origin (they are PR heads: refs/pull/N/head).
set -euo pipefail
here="$(cd "$(dirname "$0")/.." && pwd)"
repo="$(git -C "$here" rev-parse --show-toplevel)"
out="$here/_inputs"
mkdir -p "$out"
while read -r name sha path; do
  case "$name" in ''|\#*) continue;; esac
  [ "$path" = "docs" ] && continue
  if [ -f "$out/$name/.commit" ] && [ "$(cat "$out/$name/.commit")" = "$sha" ]; then echo "ok   $name @ $sha (cached)"; continue; fi
  if ! git -C "$repo" cat-file -e "$sha^{commit}" 2>/dev/null; then
    git -C "$repo" fetch -q --no-tags origin "$sha" || git -C "$repo" fetch -q --no-tags origin '+refs/pull/*/head:refs/remotes/origin/pr/*'
  fi
  test "$(git -C "$repo" rev-parse "$sha^{commit}")" = "$sha"
  rm -rf "$out/$name"; mkdir -p "$out/$name"
  git -C "$repo" archive "$sha" "$path" | tar -x -C "$out/$name" --strip-components=$(echo "$path" | awk -F/ '{print NF}')
  echo "$sha" > "$out/$name/.commit"
  echo "got  $name @ $sha ($path)"
done < "$here/inputs.lock"
