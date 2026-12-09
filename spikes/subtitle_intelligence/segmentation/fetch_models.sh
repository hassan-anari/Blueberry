#!/usr/bin/env bash
# Downloads the pinned segmentation candidates listed in MODELS.json and verifies SHA-256. usage: fetch_models.sh OUT_DIR
set -euo pipefail
OUT="${1:?OUT_DIR}"; HERE="$(cd "$(dirname "$0")" && pwd)"; mkdir -p "$OUT"
python3 - "$HERE/MODELS.json" "$OUT" <<'PY'
import hashlib, json, sys, urllib.request, os
m = json.load(open(sys.argv[1])); out = sys.argv[2]
for x in m["models"]:
    p = os.path.join(out, x["file"]); url = f"https://huggingface.co/{x['repo']}/resolve/{x['revision']}/{x['path']}"
    if not os.path.exists(p): urllib.request.urlretrieve(url, p)
    h = hashlib.sha256(open(p, "rb").read()).hexdigest()
    if h != x["sha256"]: sys.exit(f"checksum mismatch {x['file']}: {h}")
    print("OK", x["file"], x["bytes"])
PY
