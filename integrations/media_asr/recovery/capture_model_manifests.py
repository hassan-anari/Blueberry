#!/usr/bin/env python3
"""PH06-DUR-I01 (DUR-4): capture the issued ASR model manifests + signatures as text only, verified against pins.json.

For each model package registered in pins.json "issued" (id prefix bb.asr.), find <id>-<version>.manifest.json and its
.manifest.json.sig under --dist, require both SHA-256 values to equal the issued identity, and copy ONLY those two text
files to --out. Archives and weights are never copied. If integrations/media_asr/issued/ already holds a committed copy,
it must be byte-identical (committed == rebuilt == pinned). Exit 1 on any difference.
"""
import argparse, glob, hashlib, json, os, shutil, sys

ap = argparse.ArgumentParser()
ap.add_argument("--pins", required=True); ap.add_argument("--dist", required=True)
ap.add_argument("--out", required=True); ap.add_argument("--committed", required=True)
a = ap.parse_args()
sha = lambda p: hashlib.sha256(open(p, "rb").read()).hexdigest()
models = [p for p in json.load(open(a.pins, encoding="utf-8"))["issued"]["packages"] if p["id"].startswith("bb.asr.")]
assert len(models) == 3, f"expected 3 issued model packages, found {len(models)}"
os.makedirs(a.out, exist_ok=True)
bad = 0
for p in models:
    base = f"{p['id']}-{p['version']}.manifest.json"
    for name, key in ((base, "manifest_sha256"), (base + ".sig", "sig_sha256")):
        hits = glob.glob(os.path.join(a.dist, "**", name), recursive=True)
        if len(hits) != 1:
            print(f"FAIL {name}: {len(hits)} copies in dist"); bad += 1; continue
        h = sha(hits[0]); ok = h == p[key]
        committed = os.path.join(a.committed, name)
        cm = "absent" if not os.path.exists(committed) else ("identical" if sha(committed) == h else "DIFFERENT")
        print(f"{name} sha256={h} pinned={p[key]} pinned_match={ok} committed={cm}")
        if not ok or cm == "DIFFERENT":
            bad += 1; continue
        shutil.copyfile(hits[0], os.path.join(a.out, name))
leftover = [f for f in os.listdir(a.out) if not (f.endswith(".manifest.json") or f.endswith(".manifest.json.sig"))]
if leftover or len(os.listdir(a.out)) != 6:
    print(f"FAIL capture set {sorted(os.listdir(a.out))}"); bad += 1
print("DUR-4 CAPTURE", "FAIL" if bad else "OK: 6 text-only files, all equal to pins.json issued")
sys.exit(1 if bad else 0)
