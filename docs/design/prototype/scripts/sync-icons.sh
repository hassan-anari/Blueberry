#!/bin/sh
# Dev helper: copy the Lucide icons listed in icons.txt from a local lucide-static package into assets/icons.
# usage: sh scripts/sync-icons.sh /path/to/lucide-static/package
set -e; SRC="$1/icons"; DIR=$(dirname "$0")/..
for n in $(cat "$DIR/scripts/icons.txt"); do [ -f "$SRC/$n.svg" ] && cp "$SRC/$n.svg" "$DIR/assets/icons/" || echo "missing $n"; done
