#!/usr/bin/env python3
"""Write pack.json (Director Asset Pack descriptor, schema blueberry.director.asset-pack/1) with every file's size + SHA-256.
usage: pack_manifest.py <pack_dir> <id> <version> <kind> <title_en> <title_fa> [--requires-pack id@version ...]"""
import hashlib, json, os, sys
d, pid, ver, kind, ten, tfa = sys.argv[1:7]
deps = [a for i, a in enumerate(sys.argv) if i > 0 and sys.argv[i - 1] == "--requires-pack"]
files = []
for dp, _, fs in os.walk(d):
    for f in fs:
        p = os.path.relpath(os.path.join(dp, f), d).replace(os.sep, "/")
        if p == "pack.json": continue
        b = open(os.path.join(d, p), "rb").read()
        files.append({"path": p, "bytes": len(b), "sha256": hashlib.sha256(b).hexdigest()})
files.sort(key=lambda x: x["path"])
pk = {"schema": "blueberry.director.asset-pack/1", "id": pid, "version": ver, "kind": kind, "title": {"en": ten, "fa": tfa},
      "license": "CC0-1.0", "provenance": "PROVENANCE.json" if os.path.exists(os.path.join(d, "PROVENANCE.json")) else "ASSETS.json",
      "requires": {"director_api": ">=2", "renderer_caps": {"cpu": "detail-texture", "gpu": "pbr"}},
      "materials": "materials.json" if os.path.exists(os.path.join(d, "materials.json")) else None,
      "bindings": "bindings.json" if os.path.exists(os.path.join(d, "bindings.json")) else None,
      "dependencies": deps, "files": files}
json.dump({k: v for k, v in pk.items() if v is not None}, open(os.path.join(d, "pack.json"), "w"), indent=1)
print(pid, ver, len(files), "files", sum(f["bytes"] for f in files), "bytes")
