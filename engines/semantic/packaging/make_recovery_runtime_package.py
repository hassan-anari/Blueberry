#!/usr/bin/env python3
"""PH06-SEM-FP32-I04: distribution-format ENGINEERING runtime package for the recovered static-CRT Semantic runtime.

    make_recovery_runtime_package.py --onnxruntime DLL --plugin DLL --notices TXT --ort-license TXT --sysimports JSON
                                     --out DIST [--source-sha SHA] [--id runtime.semantic-ort] [--version 1.32.0-bb.1]

Emits, in the D-PACKAGES schema-1 layout (the same shape tests/packages/pkg_fixture.c fx_package writes for kind
"runtime", signing class native):
    DIST/packages/<id>/<id>-<ver>.zip               bin/bbss_ort.dll, bin/bb_onnxruntime_mt.dll, runtime.manifest.json,
                                                    licenses/ThirdPartyNotices-onnxruntime.txt, licenses/LICENSE-onnxruntime.txt
    DIST/packages/<id>/<id>-<ver>.manifest.json     package manifest (exact file digests, archive digest)
    DIST/packages/<id>/<id>-<ver>.manifest.json.sig Ed25519 signature with the ENGINEERING TEST key
                                                    "test-j-semantic-runtime" (public seed; refused by every production build)
    DIST/test-trust-runtime.json                    the TEST public key
    DIST/RUNTIME_PACKAGE.json                       identities (archive, manifest, signature, files, installed size)
Deterministic: fixed zip timestamps/attributes, sorted entries, canonical JSON. This is NOT a production identity:
production signing produces a new manifest signature and is out of scope (owner D6). The historical version 1.32.0
(payload 84a0486d..., never issued a manifest) is never reused.
"""
import argparse, hashlib, io, json, os, sys, zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import ed25519_ref  # noqa: E402

DOMAIN = b"blueberry.package-manifest.v1"
KEY_ID = "test-j-semantic-runtime"
SEED = hashlib.sha256(b"blueberry.test-fixture.j-semantic.runtime.v1 (public seed, test signing only)").digest()
HIST_VERSION = "1.32.0"


def sha(b):
    return hashlib.sha256(b).hexdigest()


def zip_payload(files):
    buf = io.BytesIO()
    with zipfile.ZipFile(buf, "w", zipfile.ZIP_DEFLATED, compresslevel=6) as z:
        for rel in sorted(files):
            zi = zipfile.ZipInfo(rel, date_time=(2026, 12, 12, 0, 0, 0))
            zi.compress_type = zipfile.ZIP_DEFLATED
            zi.external_attr = 0o644 << 16
            zi.create_system = 0  # same header bytes on every OS (Python's default is 0 on Windows, 3 elsewhere)
            z.writestr(zi, files[rel])
    return buf.getvalue()


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--onnxruntime", required=True); ap.add_argument("--plugin", required=True)
    ap.add_argument("--notices", required=True); ap.add_argument("--ort-license", required=True)
    ap.add_argument("--sysimports", required=True); ap.add_argument("--out", required=True)
    ap.add_argument("--source-sha", default="unknown"); ap.add_argument("--id", default="runtime.semantic-ort")
    ap.add_argument("--version", default="1.32.0-bb.1")
    ap.add_argument("--runtime-id", default="ort-1.32.0-cpu-win-x64-staticcrt-brepro-bb.1-engineering")
    a = ap.parse_args()
    if a.version == HIST_VERSION:
        raise SystemExit("refusing: version 1.32.0 is the historical (unrecoverable) identity; a rebuild needs a new version")
    ort, plug = open(a.onnxruntime, "rb").read(), open(a.plugin, "rb").read()
    sysimp = json.load(open(a.sysimports))
    rtm = {"schema": "blueberry.runtime_manifest.v1", "runtime_id": a.runtime_id, "version": a.version, "platform": "windows-x64",
           "libraries": [{"path": "bin/bbss_ort.dll", "role": "library"}, {"path": "bin/bb_onnxruntime_mt.dll", "role": "library"}],
           "interface": None, "system_imports": sysimp, "unload_policy": "process", "shadows_system": [],
           "provenance": {"builder": "phase06-semantic-fp32-recovery (PH06-SEM-FP32-I04), engineering test trust",
                          "onnxruntime": "1.32.0 @ fab30a46491a40f5e4c968b80e8a59acbbb91b53, static MSVC CRT, /Brepro",
                          "source_revision": a.source_sha}}
    files = {"bin/bbss_ort.dll": plug, "bin/bb_onnxruntime_mt.dll": ort,
             "runtime.manifest.json": (json.dumps(rtm, indent=1, sort_keys=True) + "\n").encode(),
             "licenses/ThirdPartyNotices-onnxruntime.txt": open(a.notices, "rb").read(),
             "licenses/LICENSE-onnxruntime.txt": open(a.ort_license, "rb").read()}
    arch = zip_payload(files)
    m = {"schema": 1, "id": a.id, "version": a.version, "kind": "runtime", "license": "MIT AND LicenseRef-Blueberry-Engineering",
         "signing_class": "native", "platforms": ["windows-x64"], "core_api": {"min": 1, "max": 1},
         "module_abi": 1, "entry": "runtime.manifest.json",
         "archive": {"url": f"{a.id}-{a.version}.zip", "sha256": sha(arch), "bytes": len(arch), "unpacked_bytes": sum(len(v) for v in files.values())},
         "files": [{"path": rel, "sha256": sha(files[rel]), "bytes": len(files[rel])} for rel in sorted(files)],
         "source": {"repository": "https://github.com/hassan-anari/Blueberry", "revision": a.source_sha},
         "provenance": {"builder": "engines/semantic/packaging/make_recovery_runtime_package.py", "signing": "ENGINEERING TEST key (not production)",
                        "activation": "engineering-candidate-not-activated"}}
    mb = (json.dumps(m, indent=1, ensure_ascii=False) + "\n").encode("utf-8")
    sig = ed25519_ref.sign(SEED, DOMAIN + b"\n" + mb)
    pub = ed25519_ref.public_key(SEED)
    assert ed25519_ref.verify(pub, DOMAIN + b"\n" + mb, sig)
    sb = (json.dumps({"alg": "ed25519", "key_id": KEY_ID, "sig": sig.hex()}) + "\n").encode()
    od = os.path.join(a.out, "packages", a.id)
    os.makedirs(od, exist_ok=True)
    base = f"{a.id}-{a.version}"
    open(os.path.join(od, base + ".zip"), "wb").write(arch)
    open(os.path.join(od, base + ".manifest.json"), "wb").write(mb)
    open(os.path.join(od, base + ".manifest.json.sig"), "wb").write(sb)
    json.dump({"keys": [{"key_id": KEY_ID, "public_key_hex": pub.hex(), "allow": "native"}],
               "note": "ENGINEERING TEST key derived from a public seed; refused by every production build"},
              open(os.path.join(a.out, "test-trust-runtime.json"), "w"), indent=1)
    rec = {"id": a.id, "version": a.version, "runtime_id": a.runtime_id, "archive_name": base + ".zip", "archive_sha256": sha(arch),
           "archive_bytes": len(arch), "installed_bytes": m["archive"]["unpacked_bytes"], "manifest_sha256": sha(mb),
           "signature_sha256": sha(sb), "signing_key_id": KEY_ID, "signing_public_key_hex": pub.hex(),
           "runtime_manifest_sha256": sha(files["runtime.manifest.json"]),
           "files": {rel: {"bytes": len(files[rel]), "sha256": sha(files[rel])} for rel in sorted(files)}}
    json.dump(rec, open(os.path.join(a.out, "RUNTIME_PACKAGE.json"), "w"), indent=1, sort_keys=True)
    print(json.dumps(rec, indent=1, sort_keys=True))


if __name__ == "__main__":
    main()
