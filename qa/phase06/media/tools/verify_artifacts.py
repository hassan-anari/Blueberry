#!/usr/bin/env python3
"""PH06-G-QA01: verify the author's package artifact against its manifests and the extracted owner bundle.

    verify_artifacts.py PACKAGES_DIR BUNDLE_DIR

Checks: SHA256SUMS.txt; every manifest file entry (hash, bytes) against the ZIP member; no extra/missing members;
sum of member sizes == archive.unpacked_bytes; ZIP size/hash == archive.bytes/sha256; SIZES.json agrees; every package
file is byte-identical in the bundle; module manifest depends on the exact runtime version; runtime is kind=runtime.
Exit 0 only when everything matches.
"""
import hashlib, json, os, sys, zipfile

P, B = sys.argv[1], sys.argv[2]
bad = []


def sha(b):
    return hashlib.sha256(b).hexdigest()


for line in open(os.path.join(P, "SHA256SUMS.txt"), encoding="utf-8"):
    h, name = line.split(None, 1)
    name = name.strip().lstrip("*")
    if sha(open(os.path.join(P, name), "rb").read()) != h:
        bad.append("SHA256SUMS mismatch " + name)
sizes = json.load(open(os.path.join(P, "SIZES.json"), encoding="utf-8"))
mans = {}
for root, _, files in os.walk(os.path.join(P, "packages")):
    for f in files:
        if f.endswith(".manifest.json"):
            j = json.load(open(os.path.join(root, f), encoding="utf-8"))
            mans[j["id"]] = j
            zp = os.path.join(root, j["archive"]["url"])
            zb = open(zp, "rb").read()
            if len(zb) != j["archive"]["bytes"] or sha(zb) != j["archive"]["sha256"]:
                bad.append(j["id"] + " archive bytes/hash")
            z = zipfile.ZipFile(zp)
            names = set(z.namelist())
            total = 0
            for e in j["files"]:
                d = z.read(e["path"])
                total += len(d)
                if len(d) != e["bytes"] or sha(d) != e["sha256"]:
                    bad.append(j["id"] + " member " + e["path"])
                bp = os.path.join(B, j["id"], e["path"])
                if not os.path.exists(bp) or sha(open(bp, "rb").read()) != e["sha256"]:
                    bad.append(j["id"] + " bundle copy differs " + e["path"])
            extra = names - {e["path"] for e in j["files"]}
            if extra:
                bad.append(j["id"] + " extra members %s" % sorted(extra))
            if total != j["archive"]["unpacked_bytes"]:
                bad.append(j["id"] + " unpacked_bytes %d != %d" % (total, j["archive"]["unpacked_bytes"]))
            s = sizes.get(j["id"], {})
            if s.get("archive_bytes") != j["archive"]["bytes"] or s.get("installed_bytes") != total or s.get("files") != len(j["files"]):
                bad.append(j["id"] + " SIZES.json disagrees")
            print("%-20s %-12s kind=%-14s zip=%d installed=%d files=%d" % (j["id"], j["version"], j["kind"], len(zb), total, len(j["files"])))
m, r = mans.get("module.media"), mans.get("runtime.ffmpeg-min")
if not m or not r:
    bad.append("missing manifest")
else:
    deps = {d["id"]: d["version"] for d in m.get("dependencies", [])}
    if deps.get("runtime.ffmpeg-min") != "=" + r["version"]:
        bad.append("module dependency %s != =%s" % (deps.get("runtime.ffmpeg-min"), r["version"]))
    if r["kind"] != "runtime" or m["kind"] != "native_module":
        bad.append("kinds")
    if m.get("capabilities") != ["media@1"]:
        bad.append("capabilities")
    print("module depends on runtime.ffmpeg-min", deps.get("runtime.ffmpeg-min"), "; runtime entry", r.get("entry"), "; signing", m["provenance"]["signing"])
for x in bad:
    print("BAD", x)
print("RESULT", "PASS" if not bad else "FAIL")
sys.exit(1 if bad else 0)
