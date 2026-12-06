#!/usr/bin/env python3
"""Measured size inventory of the staged unified application (QA only): per file, per component, and duplicate
content (same SHA-256 stored more than once) across the given directories. JSON to stdout."""
import hashlib, json, os, sys

files = []
for d in sys.argv[1:]:
    if not os.path.isdir(d):
        continue
    for root, _, fs in os.walk(d):
        for f in fs:
            p = os.path.join(root, f)
            files.append({"path": os.path.relpath(p).replace("\\", "/"), "bytes": os.path.getsize(p),
                          "sha256": hashlib.sha256(open(p, "rb").read()).hexdigest()})
by_hash = {}
for f in files:
    by_hash.setdefault(f["sha256"], []).append(f)
dups = [{"sha256": h, "bytes": v[0]["bytes"], "copies": len(v), "paths": [x["path"] for x in v]} for h, v in by_hash.items() if len(v) > 1]
comp = {}
for f in files:
    k = "/".join(f["path"].split("/")[:3])
    comp[k] = comp.get(k, 0) + f["bytes"]
print(json.dumps({"total_bytes": sum(f["bytes"] for f in files), "files": len(files), "by_component": comp,
                  "duplicate_bytes": sum(d["bytes"] * (d["copies"] - 1) for d in dups), "duplicates": dups, "inventory": files}, indent=1))
