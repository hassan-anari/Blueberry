#!/usr/bin/env python3
"""PH06-GH01 GH5: verify the pinned engineering packages and lay them out like the package manager's store.

    verify_inputs.py --pins pins.json --media-art DIR --asr-art DIR --store ROOT --evidence DIR
                     [--models-dist DIR]   (ASR model packages rebuilt by the unmodified ASR make_packages.py)

For module.media 1.0.2, runtime.ffmpeg-min 8.1.4-bb.3 and module.asr 1.0.0 (from their authoritative runs, never
rebuilt): manifest bytes == pin, Ed25519 signature over "blueberry.package-manifest.v1\\n" + manifest with the pinned test
key of its class, archive SHA-256/bytes == manifest == pin, safe extraction into ROOT/store/<id>/<version>/payload, every
payload file SHA-256/bytes == manifest (and nothing extra), dependency module.media -> runtime.ffmpeg-min satisfied.
For the model packages: signatures, payload hashes, and whether each rebuilt archive is byte-identical to the one ASR
run 48327097364 tested. Writes EVIDENCE/inputs.json and copies every manifest + signature there. Exit 1 on any failure.
"""
import argparse, hashlib, json, os, shutil, sys, zipfile

from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PublicKey
from cryptography.exceptions import InvalidSignature

DOMAIN = b"blueberry.package-manifest.v1"
ap = argparse.ArgumentParser()
ap.add_argument("--pins", required=True)
ap.add_argument("--media-art", required=True)
ap.add_argument("--asr-art", required=True)
ap.add_argument("--store", required=True)
ap.add_argument("--evidence", required=True)
ap.add_argument("--models-dist")
a = ap.parse_args()
pins = json.load(open(a.pins, encoding="utf-8"))
keys = {k["key_id"]: k for k in pins["test_keys"]}
os.makedirs(a.evidence, exist_ok=True)
fails, out = [], {"packages": [], "models": []}


def sha(b):
    return hashlib.sha256(b).hexdigest()


def check(cond, msg):
    if not cond:
        fails.append(msg)
        print("FAIL", msg)
    return cond


def verify_sig(mbytes, sigbytes, cls):
    s = json.loads(sigbytes)
    k = keys.get(s.get("key_id"))
    if not k or s.get("alg") != "ed25519" or k["allow"] != cls:
        return False, s.get("key_id")
    try:
        Ed25519PublicKey.from_public_bytes(bytes.fromhex(k["public_key_hex"])).verify(bytes.fromhex(s["sig"]), DOMAIN + b"\n" + mbytes)
        return True, s["key_id"]
    except InvalidSignature:
        return False, s["key_id"]


def extract(zpath, man, dest):
    with open(zpath, "rb") as f:
        zb = f.read()
    check(sha(zb) == man["archive"]["sha256"] and len(zb) == man["archive"]["bytes"], f"{man['id']}: archive hash/size != manifest")
    if os.path.exists(dest):
        shutil.rmtree(dest)
    os.makedirs(dest)
    want = {f["path"]: f for f in man["files"]}
    seen = set()
    with zipfile.ZipFile(zpath) as z:
        for i in z.infolist():
            n = i.filename
            if n.endswith("/"):
                continue
            check(not n.startswith("/") and ".." not in n.split("/") and ":" not in n and "\\" not in n, f"{man['id']}: unsafe path {n}")
            data = z.read(i)
            f = want.get(n)
            check(f is not None, f"{man['id']}: file {n} not in manifest")
            if f:
                check(sha(data) == f["sha256"] and len(data) == f["bytes"], f"{man['id']}: {n} hash/size != manifest")
            p = os.path.join(dest, *n.split("/"))
            os.makedirs(os.path.dirname(p), exist_ok=True)
            open(p, "wb").write(data)
            seen.add(n)
    check(seen == set(want), f"{man['id']}: payload files != manifest ({sorted(set(want) ^ seen)[:4]})")
    return sha(zb)


for pk in pins["packages"]:
    art = a.asr_art if pk["id"] == "module.asr" else a.media_art
    d = os.path.join(art, *pk["artifact_path"].strip("/").split("/"))
    mp = os.path.join(d, f"{pk['id']}-{pk['version']}.manifest.json")
    mb, sb = open(mp, "rb").read(), open(mp + ".sig", "rb").read()
    man = json.loads(mb)
    check(sha(mb) == pk["manifest_sha256"] and sha(sb) == pk["sig_sha256"], f"{pk['id']}: manifest/sig bytes != pin")
    ok, kid = verify_sig(mb, sb, man["signing_class"])
    check(ok, f"{pk['id']}: signature invalid (key {kid})")
    check(man["archive"]["sha256"] == pk["archive_sha256"] and man["archive"]["bytes"] == pk["archive_bytes"], f"{pk['id']}: archive pin")
    dest = os.path.join(a.store, "store", pk["id"], pk["version"], "payload")
    zs = extract(os.path.join(d, man["archive"]["url"]), man, dest)
    eh = sha(open(os.path.join(dest, *man["entry"].split("/")), "rb").read())
    check(eh == pk["entry_sha256"], f"{pk['id']}: entry {man['entry']} hash")
    shutil.copy(mp, os.path.join(a.evidence, os.path.basename(mp)))
    shutil.copy(mp + ".sig", os.path.join(a.evidence, os.path.basename(mp) + ".sig"))
    out["packages"].append({"id": pk["id"], "version": pk["version"], "kind": man["kind"], "license": man["license"],
                            "source_revision": man.get("source", {}).get("revision"), "provenance_run": man.get("provenance", {}).get("run"),
                            "signature_key": kid, "signature_valid": ok, "manifest_sha256": sha(mb), "archive_sha256": zs,
                            "archive_bytes": man["archive"]["bytes"], "unpacked_bytes": man["archive"]["unpacked_bytes"],
                            "entry": man["entry"], "entry_sha256": eh, "dependencies": man.get("dependencies", []),
                            "payload": dest, "files": man["files"]})
byid = {p["id"]: p for p in out["packages"]}
dep = [x for x in byid["module.media"]["dependencies"] if x["id"] == "runtime.ffmpeg-min"]
check(dep and dep[0]["version"] == "=" + byid["runtime.ffmpeg-min"]["version"], "module.media dependency on runtime.ffmpeg-min not satisfied")
check(not byid["module.asr"]["dependencies"], "module.asr must not depend on the FFmpeg runtime (no decoder in ASR)")

if a.models_dist:
    ref = pins["asr_model_zip_sha256_run48327097364"]
    for mp in sorted(__import__("glob").glob(os.path.join(a.models_dist, "packages", "bb.asr.fa.*", "*.manifest.json"))):
        mb, sb = open(mp, "rb").read(), open(mp + ".sig", "rb").read()
        man = json.loads(mb)
        ok, kid = verify_sig(mb, sb, man["signing_class"])
        check(ok, f"{man['id']}: model signature invalid")
        zp = os.path.join(os.path.dirname(mp), man["archive"]["url"])
        zs = sha(open(zp, "rb").read())
        same = ref.get(os.path.basename(zp)) == zs
        store_dir = os.path.join(a.store, "store", man["id"], man["version"])
        extract(zp, man, os.path.join(store_dir, "payload"))
        shutil.copy(mp, os.path.join(store_dir, "manifest.json"))
        shutil.copy(mp + ".sig", os.path.join(store_dir, "manifest.sig"))
        shutil.copy(mp, os.path.join(a.evidence, os.path.basename(mp)))
        shutil.copy(mp + ".sig", os.path.join(a.evidence, os.path.basename(mp) + ".sig"))
        out["models"].append({"id": man["id"], "version": man["version"], "signature_key": kid, "signature_valid": ok,
                              "archive_sha256": zs, "identical_to_asr_run_48327097364": same,
                              "files": [{"path": f["path"], "sha256": f["sha256"], "bytes": f["bytes"]} for f in man["files"]]})
    check(len(out["models"]) == 3, f"expected 3 model packages, found {len(out['models'])}")
    for pk in out["packages"]:     # engine packages in the store layout too (manifest next to the payload)
        d = os.path.join(a.store, "store", pk["id"], pk["version"])
        src = os.path.join(a.evidence, f"{pk['id']}-{pk['version']}.manifest.json")
        shutil.copy(src, os.path.join(d, "manifest.json"))
        shutil.copy(src + ".sig", os.path.join(d, "manifest.sig"))

out["failures"] = fails
json.dump(out, open(os.path.join(a.evidence, "inputs.json"), "w", encoding="utf-8"), indent=1)
for p in out["packages"]:
    print(f"{'OK ' if p['signature_valid'] else 'BAD'} {p['id']} {p['version']} archive {p['archive_sha256']} entry {p['entry']} {p['entry_sha256']}")
for m in out["models"]:
    print(f"{'OK ' if m['signature_valid'] else 'BAD'} {m['id']} {m['version']} archive {m['archive_sha256']} identical_to_ASR_run={m['identical_to_asr_run_48327097364']}")
print("inputs:", "PASS" if not fails else f"FAIL ({len(fails)})")
sys.exit(1 if fails else 0)
