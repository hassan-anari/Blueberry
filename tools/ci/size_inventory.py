#!/usr/bin/env python3
"""Size inventory for an engineering artifact (bytes, not estimates). Owner: A-CORE.
Usage: size_inventory.py <extracted_dir> <zip_path>  -> JSON on stdout.
Goals (PH02, not guarantees): core ZIP <= 5 MB, installed <= 20 MB."""
import json, os, sys
d, z = sys.argv[1], sys.argv[2]
files = []
for root, _, names in os.walk(d):
    for n in sorted(names):
        p = os.path.join(root, n)
        files.append({"path": os.path.relpath(p, d).replace(os.sep, "/"), "bytes": os.path.getsize(p)})
installed = sum(f["bytes"] for f in files)
zb = os.path.getsize(z)
print(json.dumps({"zip_bytes": zb, "installed_bytes": installed, "files": files,
                  "goal_zip_bytes": 5_000_000, "goal_installed_bytes": 20_000_000,
                  "zip_within_goal": zb <= 5_000_000, "installed_within_goal": installed <= 20_000_000,
                  "note": "G0 skeleton only; not representative of the Phase 02 core footprint"}, indent=1))
