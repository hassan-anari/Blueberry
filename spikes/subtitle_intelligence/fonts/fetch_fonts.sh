#!/usr/bin/env bash
# Reconstructs the base (bundled) fonts used by libbbsi tests, the Lab and the portable package.
# Pinned release archives; each archive and each extracted font is verified by SHA-256 (fonts/FONTS.lock).
# usage: fetch_fonts.sh OUT_DIR
set -euo pipefail
OUT="${1:?OUT_DIR}"; HERE="$(cd "$(dirname "$0")" && pwd)"; mkdir -p "$OUT"; T="$(mktemp -d)"
dl() { curl -fsSL --retry 3 -o "$2" "$1"; echo "$3  $2" | sha256sum -c - >/dev/null || { echo "checksum mismatch: $1" >&2; exit 1; }; }
dl https://github.com/rastikerdar/vazirmatn/releases/download/v33.003/vazirmatn-v33.003.zip "$T/vz.zip" 0a9afd41967e6f57096a56a181a23f81a2b999b62f1f2a4e4b26736580854fdb
dl https://github.com/rsms/inter/releases/download/v4.1/Inter-4.1.zip "$T/inter.zip" 9883fdd4a49d4fb66bd8177ba6625ef9a64aa45899767dde3d36aa425756b11e
dl "https://github.com/google/fonts/raw/8b0a1d0f5983c89bc2b93f1b5fb55f9e252744b5/ofl/notoemoji/NotoEmoji%5Bwght%5D.ttf" "$OUT/NotoEmoji[wght].ttf" de6c18832938afc99caf132b39d6a30a19bac7f2e812e28db2535b4608d27551
curl -fsSL --retry 3 -o "$OUT/NotoEmoji-OFL.txt" https://github.com/google/fonts/raw/8b0a1d0f5983c89bc2b93f1b5fb55f9e252744b5/ofl/notoemoji/OFL.txt   # monochrome emoji fallback (renderer chain)
(cd "$T" && unzip -oq vz.zip -d vz && unzip -oq inter.zip -d inter)
for f in Regular Medium SemiBold Bold; do cp "$T/vz/fonts/ttf/Vazirmatn-$f.ttf" "$OUT/"; done
cp "$T/vz/OFL.txt" "$OUT/Vazirmatn-OFL.txt"
for f in Regular Medium SemiBold Bold; do cp "$T/inter/extras/ttf/Inter-$f.ttf" "$OUT/"; done; cp "$T/inter/LICENSE.txt" "$OUT/Inter-OFL.txt"
(cd "$OUT" && sha256sum -c "$HERE/FONTS.lock")
rm -rf "$T"
