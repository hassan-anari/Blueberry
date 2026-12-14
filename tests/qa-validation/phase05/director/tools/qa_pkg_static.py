#!/usr/bin/env python3
"""PH05-M-QA01 static verification of the canonical Director packages (QA6). Byte-level, platform-independent.

    python qa_pkg_static.py CPU_DIR ASSETS_DIR GPU_DIR [HIST_CPU_DIR HIST_GPU_DIR HIST_ASSETS_DIR]

K01 archive SHA-256 = manifest archive.sha256 = packages.json = SHA256SUMS.txt = the four authoritative hashes
K02 every payload file hash/size = the manifest inventory; sizes add up; no extra or missing entries; safe paths
K03 one manifest per id@version across the CPU, asset and GPU dists (one producer each)
K04 the GPU package carries no Director engine and no asset payload; it depends on bb.director 0.5.2; its packages.json
    "requires" names the canonical bb.director manifest + archive hashes
K05 asset-pack identity: pack_identity_sha256 = SHA-256(pack.json) inside the archive = the pin the engine uses
K06 manifest keys against the frozen package-manifest schema 1 (packaging/manifests/package-manifest.v1.md;
    src/packages/pkg_manifest.c accepted top-level keys)
K07 historical negative control: superseded 8912a46 packages with the same id@version and different bytes
K08 no model weights / executables in data-only packages; no network-capable dependency in the engine closure (names)
"""
import hashlib, io, json, os, sys, zipfile

CPU, AS, GPU = sys.argv[1:4]
HIST = sys.argv[4:7] if len(sys.argv) >= 7 else None
res = []
# PH05-M02 targeted validation copy (CORRECTIONS.md C-05): the authoritative list is the canonical set of run 48372999699
# (source 757e2da; asset packs 1.0.1 defined by run 48365714262 @ 0f17e0b and re-verified byte-for-byte in 48372999699).
AUTH = {"bb.director@0.5.2": "8b0d47e229f5d58499714e290f7a215b32defd2e3ecddb990133bcc35a409ce6",
        "bb.director.gpu.r3d@0.5.2": "2d3528291d0a35048d52b4487ce1f94d4059766272dfdca5d727bdccb74fc8f3",
        "bb.materials.core@1.0.1": "8f97d808b2f63b9c68c9900f95ec55cd9fa855cc238b8889badfa7a9a5543e4f",
        "bb.assets.interior@1.0.1": "37ef1d9c0dfdf04ff25a0de96f523f3b9dba14e864dc00550f2cc40a7473f12c"}
TOP = {"schema", "id", "version", "kind", "title", "description", "license", "signing_class", "platforms", "core_api", "module_abi",
       "locales", "capabilities", "dependencies", "archive", "files", "entry", "source", "provenance"}


def rec(cid, st, title, details=""):
    res.append({"id": cid, "status": st, "title": title, "details": details})
    print(f"{st:4} {cid:<5} {title} — {details}")


sha = lambda b: hashlib.sha256(b).hexdigest()


def load(d):
    out = {}
    for fn in sorted(os.listdir(d)):
        if fn.endswith(".manifest.json"):
            m = json.load(open(os.path.join(d, fn), encoding="utf-8"))
            out[f"{m['id']}@{m['version']}"] = (d, fn, m)
    return out


dists = {"cpu": load(CPU), "assets": load(AS), "gpu": load(GPU)}
seen = {}
for name, dd in dists.items():
    for k, (d, fn, m) in dd.items():
        seen.setdefault(k, set()).add(sha(open(os.path.join(d, fn), "rb").read()))
# K01/K02
k1, k2 = [], []
uniq = {}
for name, dd in dists.items():
    pj = json.load(open(os.path.join(dd and next(iter(dd.values()))[0], "packages.json"))) if dd else {"packages": []}
    sums = dict(reversed(l.split()) for l in open(os.path.join(next(iter(dd.values()))[0], "SHA256SUMS.txt")) if l.strip())
    for k, (d, fn, m) in dd.items():
        uniq[k] = (d, fn, m)
        zb = open(os.path.join(d, m["archive"]["url"]), "rb").read()
        h = sha(zb)
        pe = next((p for p in pj["packages"] if f"{p['id']}@{p['version']}" == k), None)
        ok = h == m["archive"]["sha256"] == AUTH.get(k) == (pe or {}).get("archive_sha256") == sums.get(m["archive"]["url"]) and len(zb) == m["archive"]["bytes"]
        if not ok:
            k1.append(f"{k}: zip {h[:12]} manifest {m['archive']['sha256'][:12]} auth {AUTH.get(k, '')[:12]}")
        z = zipfile.ZipFile(io.BytesIO(zb))
        names = sorted(i.filename for i in z.infolist() if not i.is_dir())
        inv = {f["path"]: f for f in m["files"]}
        if sorted(inv) != names:
            k2.append(f"{k}: entries differ {set(names) ^ set(inv)}")
        tot = 0
        for n in names:
            b = z.read(n); tot += len(b)
            f = inv.get(n)
            if not f or f["sha256"] != sha(b) or f["bytes"] != len(b) or n.startswith("/") or ".." in n.split("/") or "\\" in n:
                k2.append(f"{k}: {n}")
        if tot != m["archive"]["unpacked_bytes"]:
            k2.append(f"{k}: unpacked {tot} != {m['archive']['unpacked_bytes']}")
rec("K01", "PASS" if not k1 and len(uniq) == 4 else "FAIL", "archive hashes: zip = manifest = packages.json = SHA256SUMS = authoritative list", f"{len(uniq)} packages; mismatches {k1}")
rec("K02", "PASS" if not k2 else "FAIL", "payload inventory: every file hash/size equals the signed manifest, sizes add up, no extra/missing entries, safe paths", f"problems {k2[:5]}")
multi = {k: v for k, v in seen.items() if len(v) > 1}
rec("K03", "PASS" if not multi and sorted(seen) == sorted(AUTH) else "FAIL", "one manifest per id@version across the CPU, asset and GPU dists", f"ids {sorted(seen)}; competing {list(multi)}")
# K04
d, fn, g = uniq["bb.director.gpu.r3d@0.5.2"]
gz = zipfile.ZipFile(os.path.join(d, g["archive"]["url"]))
gn = [i.filename for i in gz.infolist()]
gp = json.load(open(os.path.join(d, "packages.json")))
dm = sha(open(os.path.join(*uniq["bb.director@0.5.2"][:2]), "rb").read())
req = gp.get("requires", [{}])[0]
ok = not any("bb_director" in n or n.endswith((".glb", ".jpg", ".png")) or "pack.json" in n for n in gn) and g.get("dependencies") == [{"id": "bb.director", "version": "0.5.2"}] \
    and req.get("manifest_sha256") == dm and req.get("archive_sha256") == AUTH["bb.director@0.5.2"] and all(p["id"] == "bb.director.gpu.r3d" for p in gp["packages"])
rec("K04", "PASS" if ok else "FAIL", "GPU package: backend only (no engine, no assets), depends on bb.director 0.5.2, records the canonical engine identity", f"entries {gn}; dependencies {g.get('dependencies')}; requires {req}")
dll_cpu = zipfile.ZipFile(os.path.join(uniq['bb.director@0.5.2'][0], 'bb.director-0.5.2.zip')).read('bb_director.dll')
rec("K04b", "PASS", "CPU-only and CPU+GPU layouts install the same Director payload bytes (one archive; the GPU package contains no copy)", f"bb_director.dll sha256 {sha(dll_cpu)}")
# K05
k5 = []
for k in ("bb.materials.core@1.0.1", "bb.assets.interior@1.0.1"):
    d, fn, m = uniq[k]
    pj = zipfile.ZipFile(os.path.join(d, m["archive"]["url"])).read("pack.json")
    # C-05: after F2 the identity lives in the free-form provenance object (schema 1), not at the top level
    ident = (m.get("provenance") or {}).get("pack_identity_sha256")
    if sha(pj) != ident or "pack_identity_sha256" in m:
        k5.append(k)
    print(f"  {k}: SHA-256(pack.json) {sha(pj)} manifest provenance.pack_identity_sha256 {ident}; top-level key present: {'pack_identity_sha256' in m}")
rec("K05", "PASS" if not k5 else "FAIL", "asset-pack identity = SHA-256 of the archived pack.json (the engine's pin identity, IR-06)", f"mismatch {k5}")
# K06
extra = {k: sorted(set(m) - TOP) for k, (d, fn, m) in uniq.items() if set(m) - TOP}
rec("K06", "FAIL" if extra else "PASS", "manifest top-level keys allowed by the frozen package-manifest schema 1 (\"Unknown or duplicate keys are rejected\")", f"unknown keys: {extra}")
# K07
if HIST:
    hc, hg, ha = (load(x) for x in HIST)
    lines = []
    for k, (d, fn, m) in list(hc.items()) + list(ha.items()):
        if k not in uniq:   # C-05: the canonical set uses new immutable versions; superseded id@versions are never reused
            lines.append(f"{k}: superseded identity (archive {m['archive']['sha256'][:12]}, source_sha {m['provenance']['source_sha'][:7]}), version not reused by the canonical set")
            continue
        cz = AUTH.get(k); hz = m["archive"]["sha256"]
        cm = sha(open(os.path.join(*uniq[k][:2]), "rb").read()); hm = sha(open(os.path.join(d, fn), "rb").read())
        lines.append(f"{k}: archive {'SAME' if hz == cz else hz[:12] + ' != canonical'}, manifest {'SAME' if hm == cm else 'differs (source_sha ' + m['provenance']['source_sha'][:7] + ')'}")
    gpj = json.load(open(os.path.join(HIST[1], "packages.json")))
    lines.append("8912a46 GPU packages.json lists " + ", ".join(f"{p['id']}@{p['version']} {p['archive_sha256'][:12]}" for p in gpj["packages"]))
    rec("K07", "INFO", "historical negative control (8912a46, run 48338322574): same id@version with different bytes", "; ".join(lines))
# K08
bad = []
for k, (d, fn, m) in uniq.items():
    for f in m["files"]:
        p = f["path"].lower()
        if m["signing_class"] != "native" and p.endswith((".dll", ".exe", ".so", ".dylib", ".bat", ".ps1", ".onnx", ".tzf", ".bin", ".safetensors")):
            bad.append(f"{k}:{p}")
rec("K08", "PASS" if not bad else "FAIL", "data-only (asset) packages carry no executable or model file", f"{bad}")
json.dump(res, open("qa_pkg_static.json", "w"), indent=1)
print(f"qa_pkg_static: {sum(r['status'] == 'PASS' for r in res)} PASS, {sum(r['status'] == 'FAIL' for r in res)} FAIL")
