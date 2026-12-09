#!/usr/bin/env bash
# Assembles the portable Subtitle Lab folder (artifact A) from a build tree. Works on MSYS2 (Windows) and Linux.
#   stage.sh BUILD_DIR BASE_FONTS_DIR OUT_DIR [FFMPEG_BIN_DIR]
# Layout: bb_subtitle_lab(.exe) bbsi(.exe) [FFmpeg DLLs] fonts/ catalog/{catalog.json,packages/} templates/ (empty user library)
#         example/ (fixture video + transcription + project) models/README.txt (optional ShenavaSanj pack goes to models/shenavasanj)
set -euo pipefail
B="$1"; F="$2"; O="$3"; FFBIN="${4:-}"; HERE="$(cd "$(dirname "$0")/.." && pwd)"; X=""
case "$(uname -s)" in MINGW*|MSYS*|CYGWIN*) X=".exe";; esac
rm -rf "$O"; mkdir -p "$O/fonts" "$O/templates" "$O/example" "$O/models" "$O/engines"
cp "$B/bbsi$X" "$O/"; [ -f "$B/bb_subtitle_lab$X" ] && cp "$B/bb_subtitle_lab$X" "$O/"
cp "$F"/*.ttf "$F"/*-OFL.txt "$O/fonts/" 2>/dev/null || cp "$F"/*.ttf "$O/fonts/"
if [ -n "$FFBIN" ]; then for d in avcodec avformat avutil swresample swscale; do cp "$FFBIN"/$d-*.dll "$O/"; done; fi   # only the libraries the Lab imports (avfilter is not needed)
# test catalog = initial collection + post-build families (the factory publishes into this same catalog layout)
TT="$(mktemp -d)"; cp -r "$HERE/templates/initial/." "$TT/"; rm -f "$TT/INVENTORY.json"   # never write manifests into the source tree
"$O/bbsi$X" catalog-build "$TT" "$O/catalog" >/dev/null; rm -rf "$TT"
cp "$HERE/fixtures/media/fx_main_portrait30.mp4" "$HERE/fixtures/media/fx_main.asr.json" "$HERE/fixtures/media/fx_noaudio.mp4" "$O/example/"
"$O/bbsi$X" import-asr "$O/example/fx_main.asr.json" "$O/example/project.bbcap.json" --media fx_main_portrait30.mp4 >/dev/null
cat > "$O/models/README.txt" <<'TXT'
Optional semantic model pack (ShenavaSanj-v1.0 INT8, ~163 MB) is NOT part of the base application.
Install: extract the "semantic-model" artifact so that this folder contains
  models/shenavasanj/shenavasanj_int8.onnx
  models/shenavasanj/vocab.txt
  engines/bb_sem_shenavasanj.dll
Without it the Lab uses the built-in rule-based and frequency providers (no download, fully offline).
TXT
( cd "$O" && find . -type f ! -name SHA256SUMS.txt -print0 | sort -z | xargs -0 sha256sum > SHA256SUMS.txt )
echo "staged $O ($(du -sh "$O" | cut -f1))"
