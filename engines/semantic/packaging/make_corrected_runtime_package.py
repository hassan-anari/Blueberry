#!/usr/bin/env python3
"""PH06-SEM-INT07 (owner decision O-1, F-1): the corrected ENGINEERING runtime package runtime.semantic-ort 1.32.0-bb.2.

    make_corrected_runtime_package.py --from DIR_WITH_BB1 --out DIST [--source-sha SHA]

Input: the three files of the accepted, immutable runtime.semantic-ort 1.32.0-bb.1 recovered from canonical Draft
Release 479430840 (zip, manifest, signature); every digest is checked against the accepted identity first.
Output (flat, the layout the package manager imports and release_store.py stores):
    DIST/runtime.semantic-ort-1.32.0-bb.2.zip, .manifest.json, .manifest.json.sig, DIST/RUNTIME_PACKAGE.json
What changes (F-1: Foundation 1.5.0 pkg_runtime.c requires runtime.manifest.json runtime_id == package id and version ==
package version): the inner runtime.manifest.json gets runtime_id "runtime.semantic-ort" and version "1.32.0-bb.2"; the
engineering path-route identity "ort-1.32.0-cpu-win-x64-staticcrt-brepro-bb.1-engineering" is preserved separately in
its provenance. Then the archive, the package manifest (version, archive and file digests) and the TEST signature
(existing key test-j-semantic-runtime, public seed) are recomputed. What never changes: the two DLLs (byte-identical
members of bb.1, never rebuilt), the licence files, system_imports, libraries, unload_policy. bb.1 is never modified.
Deterministic (fixed zip metadata, sorted entries); the workflow builds twice and compares.
"""
import argparse, hashlib, io, json, os, sys, zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import ed25519_ref  # noqa: E402

PID = "runtime.semantic-ort"
OLD, NEW = "1.32.0-bb.1", "1.32.0-bb.2"
ENG_RUNTIME_ID = "ort-1.32.0-cpu-win-x64-staticcrt-brepro-bb.1-engineering"
ACCEPTED = {f"{PID}-{OLD}.zip": "0e40d40bb3bbae7ee06e906ba515cbee41b3b2c8d2d57985c3683efe1fe111f7",
            f"{PID}-{OLD}.manifest.json": "da8b607938b32e507bf552e9ba5989c630043a5d1afdea0d294123d2440e267e",
            f"{PID}-{OLD}.manifest.json.sig": "0559c35ef6f18cb10a5e5bf862c1ad24fafffd6acc9d81c9c663a89b714d43a6"}
DLLS = {"bin/bbss_ort.dll": "2b90e559ed365f4208394a9d24496bcfd35d42bc9ec6ad039713fb0be6fe1b00",
        "bin/bb_onnxruntime_mt.dll": "67beeb1e504c8b2ea42d5cefd60ef01d0bc3080dd9e6fac72f39e4f653d1b11e"}
DOMAIN = b"blueberry.package-manifest.v1"
KEY_ID = "test-j-semantic-runtime"
SEED = hashlib.sha256(b"blueberry.test-fixture.j-semantic.runtime.v1 (public seed, test signing only)").digest()
PUB = "7b9eb51f1a40781728ccb5e606bec1b11b4af0dba7acaf25e13ac2a70142a5c2"
WEIGHT_EXT = (".onnx", ".ort", ".safetensors", ".pt", ".pth", ".gguf", ".ckpt")


def sha(b):
    return hashlib.sha256(b).hexdigest()


def zip_payload(files):   # identical to make_recovery_runtime_package.zip_payload (the bb.1 producer)
    buf = io.BytesIO()
    with zipfile.ZipFile(buf, "w", zipfile.ZIP_DEFLATED, compresslevel=6) as z:
        for rel in sorted(files):
            zi = zipfile.ZipInfo(rel, date_time=(2026, 12, 12, 0, 0, 0))
            zi.compress_type = zipfile.ZIP_DEFLATED
            zi.external_attr = 0o644 << 16
            zi.create_system = 0
            z.writestr(zi, files[rel])
    return buf.getvalue()


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--from", dest="src", required=True); ap.add_argument("--out", required=True)
    ap.add_argument("--source-sha", default="unknown")
    a = ap.parse_args()
    if ed25519_ref.public_key(SEED).hex() != PUB:
        raise SystemExit("TEST key derivation mismatch")
    old = {}
    for n, h in ACCEPTED.items():
        b = open(os.path.join(a.src, n), "rb").read()
        if sha(b) != h:
            raise SystemExit(f"refusing: {n} is not the accepted bb.1 identity ({sha(b)})")
        old[n] = b
    om = json.loads(old[f"{PID}-{OLD}.manifest.json"])
    sig = json.loads(old[f"{PID}-{OLD}.manifest.json.sig"])
    if sig["key_id"] != KEY_ID or not ed25519_ref.verify(bytes.fromhex(PUB), DOMAIN + b"\n" + old[f"{PID}-{OLD}.manifest.json"], bytes.fromhex(sig["sig"])):
        raise SystemExit("refusing: bb.1 TEST signature does not verify")
    z = zipfile.ZipFile(io.BytesIO(old[f"{PID}-{OLD}.zip"]))
    files = {i.filename: z.read(i) for i in z.infolist() if not i.filename.endswith("/")}
    if {k: sha(v) for k, v in files.items()} != {f["path"]: f["sha256"] for f in om["files"]}:
        raise SystemExit("refusing: bb.1 archive members differ from its manifest")
    for k, h in DLLS.items():
        if sha(files[k]) != h:
            raise SystemExit(f"refusing: {k} is not the accepted DLL")
    if any(k.lower().endswith(WEIGHT_EXT) for k in files):
        raise SystemExit("refusing: weight-like member")
    rtm_old = files["runtime.manifest.json"]
    rtm = json.loads(rtm_old)
    if rtm["runtime_id"] != ENG_RUNTIME_ID or rtm["version"] != OLD:
        raise SystemExit("refusing: unexpected bb.1 runtime manifest identity")
    # the correction: package identity + version; the engineering path-route identity kept separately in provenance
    rtm["runtime_id"] = PID
    rtm["version"] = NEW
    rtm["provenance"] = dict(rtm.get("provenance") or {})
    rtm["provenance"].update({
        "engineering_runtime_id": ENG_RUNTIME_ID,
        "corrected_by": "PH06-SEM-INT07 (owner O-1): runtime_id/version = package id/version (Foundation 1.5.0 pkg_runtime.c); DLLs byte-identical to 1.32.0-bb.1",
        "supersedes": {"package": f"{PID}@{OLD}", "manifest_sha256": ACCEPTED[f"{PID}-{OLD}.manifest.json"],
                       "runtime_manifest_sha256": sha(rtm_old)},
        "correction_source_revision": a.source_sha})
    files["runtime.manifest.json"] = (json.dumps(rtm, indent=1, sort_keys=True) + "\n").encode()
    arch = zip_payload(files)
    m = dict(om)
    m["version"] = NEW
    m["archive"] = {"url": f"{PID}-{NEW}.zip", "sha256": sha(arch), "bytes": len(arch), "unpacked_bytes": sum(len(v) for v in files.values())}
    m["files"] = [{"path": rel, "sha256": sha(files[rel]), "bytes": len(files[rel])} for rel in sorted(files)]
    m["source"] = dict(om["source"]); m["source"]["revision"] = a.source_sha
    m["provenance"] = dict(om["provenance"])
    m["provenance"].update({"builder": "engines/semantic/packaging/make_corrected_runtime_package.py",
                            "supersedes": f"{PID}@{OLD} manifest {ACCEPTED[f'{PID}-{OLD}.manifest.json']} (not installable: inner runtime_id != package id)",
                            "dlls": "byte-identical to the accepted bb.1 members; not rebuilt"})
    mb = (json.dumps(m, indent=1, ensure_ascii=False) + "\n").encode("utf-8")
    s = ed25519_ref.sign(SEED, DOMAIN + b"\n" + mb)
    assert ed25519_ref.verify(bytes.fromhex(PUB), DOMAIN + b"\n" + mb, s)
    sb = (json.dumps({"alg": "ed25519", "key_id": KEY_ID, "sig": s.hex()}) + "\n").encode()
    os.makedirs(a.out, exist_ok=True)
    base = f"{PID}-{NEW}"
    out = {base + ".zip": arch, base + ".manifest.json": mb, base + ".manifest.json.sig": sb}
    for n, b in out.items():
        open(os.path.join(a.out, n), "wb").write(b)
    rec = {"id": PID, "version": NEW, "runtime_id": PID, "engineering_runtime_id": ENG_RUNTIME_ID,
           "archive_name": base + ".zip", "archive_sha256": sha(arch), "archive_bytes": len(arch),
           "installed_bytes": m["archive"]["unpacked_bytes"], "manifest_sha256": sha(mb), "manifest_bytes": len(mb),
           "signature_sha256": sha(sb), "signature_bytes": len(sb), "signing_key_id": KEY_ID, "signing_public_key_hex": PUB,
           "runtime_manifest_sha256": sha(files["runtime.manifest.json"]),
           "members": {rel: {"bytes": len(files[rel]), "sha256": sha(files[rel])} for rel in sorted(files)},
           "supersedes": {f"{PID}@{OLD}": ACCEPTED}}
    json.dump(rec, open(os.path.join(a.out, "RUNTIME_PACKAGE.json"), "w"), indent=1, sort_keys=True)
    print(json.dumps(rec, indent=1, sort_keys=True))


if __name__ == "__main__":
    main()
