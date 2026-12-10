#!/usr/bin/env python3
"""Optional ASR packages and an installed-store image for tests (H-ASR, PH06-H01). Engineering/test only.

    make_packages.py fetch  --cache DIR                       download + verify the pinned model files (test acquisition)
    make_packages.py build  --cache DIR --module bb_asr.dll --out DIST [--source-sha SHA] [--run-url URL]
                            [--test-store]

Outputs (DIST):
  packages/module.asr/<id>-<v>.{zip,manifest.json,manifest.json.sig}   native module package (engine DLL + manifest)
  packages/<model id>/...                                               one model package per pack (class model)
  store/store/<id>/<version>/{manifest.json,manifest.sig,payload/...}   the package manager's installed layout
                                                                        (src/packages: store/<id>/<version>), used by
                                                                        the harness as BBF_ROOT_PACKAGES
  with --test-store: additional deliberately broken packs (bb.asr.test.*) in the store for negative tests
  test-trust.json, SIZES.json, SHA256SUMS.txt

The engine package and the model packs are separate from the Core distribution and from each other: a model pack is
data only (no executable), selectable and installed on demand; nothing is downloaded at startup. Manifests follow
packaging/manifests/package-manifest.v1.md (schema 1) and carry Ed25519 test signatures (key ids "test-*", refused by
every production build, F-04). Model weights are NOT committed and the DIST/packages produced here must NOT be
published: weight redistribution is not authorised (G11). CI keeps them only as short-lived private artifacts.
"""
import argparse, hashlib, io, json, os, shutil, sys, urllib.request, zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import ed25519_ref  # noqa: E402

DOMAIN = b"blueberry.package-manifest.v1"
KEYS = {
    "native": ("test-h-asr-native", hashlib.sha256(b"blueberry.test-fixture.h-asr.native.v1 (public seed, test signing only)").digest()),
    "model": ("test-h-asr-model", hashlib.sha256(b"blueberry.test-fixture.h-asr.model.v1 (public seed, test signing only)").digest()),
}
MODULE_ID, MODULE_VERSION = "module.asr", "1.1.0"
# ---- PH06-GH-R03 immutable issuance (B-1 / B-2). A package version is ISSUED once; every later build must either
# reproduce exactly the issued signed manifest bytes or refuse. Nothing here ever re-signs an issued version with other
# bytes (the 1.5.0 package manager pins (id, version, manifest_sha256): different bytes under one version break pins).
# Model packages: the signed manifest records the ISSUING revision (the commit whose build was validated, PH06-GH02
# run 48585386164 @ 3ed2ee57, 17/17), never the current checkout; with archive bytes unchanged (pinned weights,
# fixed zip timestamps) the manifest is then byte-identical in every workflow.
MODEL_ISSUE_REVISION = "3ed2ee578afb430edf7382e5d774ff523a6a0c23"
MODEL_ISSUED_MANIFEST_SHA256 = {
    "bb.asr.fa.shenava-rizeh-v1.5@1.5.0": "17bfef4a3307f8ee82a93100f76d5fb6fb9e471b4db7b4aa95ffd48d6fbcc1b9",
    "bb.asr.fa.shenava-rizeh-v1.6@1.6.0": "7d9cd9fe10b359d555b1420b1b8e289f1367d4bba2b9395b9d73a3471848205c",
    "bb.asr.fa.tinyasr-en-fa@2026.12.5": "760bd60d1dc5732d9631040f9c147e31819758670a503d3952b8710702a9e10c",
}
# module.asr 1.1.0 was issued by run 48585386164 (artifact ph06-gh02-asr-package-win64, id 16425675775). Its bb_asr.dll
# (cf5a7698...) carries a link timestamp + PDB GUID, so it can never be rebuilt byte-identically: 1.1.0 is only ever
# taken from that issued artifact (--module-package), never rebuilt. A new bb_asr.dll (linked /Brepro) needs a new version.
MODULE_ISSUED = {
    "module.asr@1.1.0": {"manifest_sha256": "6459b72e6aa3d62d704e4f63a85821885382115bc96b131fd6f9931559a7020e",
                         "sig_sha256": "92e9cc244e16c39988c702596887aa421ef9de55cdeb76581e185c5a988f6c7d",
                         "archive_sha256": "a06bbf07dedc8f18f552d22edfd145a6b94d4f546e88efbee9d236129f5e21af",
                         "entry_sha256": "cf5a769887f1b7e5ac2117860ba5c8279c52836cbb4c0b03e421179a9cba7d8b"},
    "module.asr@1.0.1": {"note": "accepted pre-1.5 identity (ASR run 48352372352); never rebuilt"},
    "module.asr@1.0.0": {"note": "accepted pre-1.5 identity (ASR run 48327097364); never rebuilt"},
}
DESCRIPTOR = "bb-asr-model.json"
LOCK = json.load(open(os.path.join(HERE, "models.lock.json"), encoding="utf-8"))


def sha256(b):
    return hashlib.sha256(b).hexdigest()


def file_sha256(p):
    h = hashlib.sha256()
    with open(p, "rb") as f:
        for b in iter(lambda: f.read(1 << 20), b""):
            h.update(b)
    return h.hexdigest()


def fetch(cache):
    os.makedirs(cache, exist_ok=True)
    for pk in LOCK["packs"]:
        for f in pk["files"]:
            d = os.path.join(cache, pk["package_id"], f["name"])
            os.makedirs(os.path.dirname(d), exist_ok=True)
            if os.path.exists(d) and os.path.getsize(d) == f["bytes"] and file_sha256(d) == f["sha256"]:
                continue
            print("download", f["url"], flush=True)
            tmp = d + ".part"
            for attempt in range(5):
                try:
                    req = urllib.request.Request(f["url"], headers={"User-Agent": "blueberry-h-asr-test"})
                    with urllib.request.urlopen(req, timeout=120) as r, open(tmp, "wb") as o:
                        shutil.copyfileobj(r, o, 1 << 20)
                    break
                except Exception as e:  # noqa
                    print(f"  attempt {attempt + 1}: {e}", flush=True)
                    if attempt == 4:
                        raise
            got = file_sha256(tmp)
            if got != f["sha256"] or os.path.getsize(tmp) != f["bytes"]:
                os.remove(tmp)
                raise SystemExit(f"checksum mismatch {f['name']}: {got}")
            os.replace(tmp, d)
    print("model files verified against models.lock.json")


def zip_payload(files):
    buf = io.BytesIO()
    with zipfile.ZipFile(buf, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        for rel in sorted(files):
            zi = zipfile.ZipInfo(rel, date_time=(2026, 12, 9, 0, 0, 0))
            zi.compress_type = zipfile.ZIP_DEFLATED
            zi.external_attr = 0o644 << 16
            z.writestr(zi, files[rel])
    return buf.getvalue()


def manifest(pid, version, kind, cls, title, license_id, files, extra, archive):
    m = {"schema": 1, "id": pid, "version": version, "kind": kind, "title": title, "license": license_id, "signing_class": cls,
         "platforms": ["windows-x64"] if cls == "native" else ["any"], "core_api": {"min": 1, "max": 1}}
    m.update(extra)
    m["archive"] = {"url": f"{pid}-{version}.zip", "sha256": sha256(archive), "bytes": len(archive),
                    "unpacked_bytes": sum(len(v) for v in files.values())}
    m["files"] = [{"path": rel, "sha256": sha256(files[rel]), "bytes": len(files[rel])} for rel in sorted(files)]
    check_manifest(m)
    return m


def check_manifest(m):
    """mirror of the src/packages/pkg_manifest.c rules (the C parser stays authoritative)"""
    allowed = {"schema", "id", "version", "kind", "title", "description", "license", "signing_class", "platforms", "core_api",
               "module_abi", "locales", "capabilities", "dependencies", "archive", "files", "entry", "source", "provenance"}
    assert set(m) <= allowed, set(m) - allowed
    native = m["signing_class"] == "native"
    assert m["kind"] in (("native_module",) if native else ("asr-model",))
    assert native == ("entry" in m) == ("module_abi" in m)
    if not native:
        exe = (".dll", ".exe", ".so", ".dylib", ".com", ".bat", ".cmd", ".ps1", ".scr", ".msi")
        assert not any(f["path"].lower().endswith(exe) for f in m["files"]), "data-only class may not list executables"
    assert sum(f["bytes"] for f in m["files"]) == m["archive"]["unpacked_bytes"]
    folded = [f["path"].lower() for f in m["files"]]
    assert len(set(folded)) == len(folded)
    for f in m["files"]:
        p = f["path"]
        assert p and not p.startswith("/") and "\\" not in p and ".." not in p.split("/") and ":" not in p, p


def sign(mbytes, cls):
    kid, seed = KEYS[cls]
    sig = ed25519_ref.sign(seed, DOMAIN + b"\n" + mbytes)
    assert ed25519_ref.verify(ed25519_ref.public_key(seed), DOMAIN + b"\n" + mbytes, sig)
    return (json.dumps({"alg": "ed25519", "key_id": kid, "sig": sig.hex()}) + "\n").encode()


def issuance_guard(pid, ver, mbytes):
    """refuse to emit an issued version with other bytes (raises SystemExit; nothing is written)"""
    key = f"{pid}@{ver}"
    want = MODEL_ISSUED_MANIFEST_SHA256.get(key) or MODULE_ISSUED.get(key, {}).get("manifest_sha256")
    if key in MODULE_ISSUED and not want:
        raise SystemExit(f"{key} is an issued identity that is never rebuilt: use a new version")
    if want and sha256(mbytes) != want:
        raise SystemExit(f"{key} would be re-issued with different bytes (manifest {sha256(mbytes)} != issued {want}): "
                         "immutable versions are never re-issued; take the issued artifact or use a new version")


def emit_package(dist, store, m, files, archive):
    pid, ver = m["id"], m["version"]
    mbytes = (json.dumps(m, indent=1, ensure_ascii=False) + "\n").encode("utf-8")
    if archive != b"PK-not-built-for-test-packs":
        issuance_guard(pid, ver, mbytes)
    sig = sign(mbytes, m["signing_class"])
    if dist:
        od = os.path.join(dist, "packages", pid)
        os.makedirs(od, exist_ok=True)
        open(os.path.join(od, f"{pid}-{ver}.zip"), "wb").write(archive)
        open(os.path.join(od, f"{pid}-{ver}.manifest.json"), "wb").write(mbytes)
        open(os.path.join(od, f"{pid}-{ver}.manifest.json.sig"), "wb").write(sig)
    if store:
        sd = os.path.join(store, "store", pid, ver)
        os.makedirs(os.path.join(sd, "payload"), exist_ok=True)
        open(os.path.join(sd, "manifest.json"), "wb").write(mbytes)
        open(os.path.join(sd, "manifest.sig"), "wb").write(sig)
        for rel, data in files.items():
            p = os.path.join(sd, "payload", rel)
            os.makedirs(os.path.dirname(p), exist_ok=True)
            open(p, "wb").write(data)
    return {"id": pid, "version": ver, "archive_bytes": len(archive), "archive_sha256": sha256(archive),
            "installed_bytes": m["archive"]["unpacked_bytes"], "manifest_sha256": sha256(mbytes), "files": len(files)}


def descriptor(pk, **over):
    d = {"schema": "blueberry.asr_model_pack.v1", "engine": "tinyasr", "engine_abi": 1, "min_tinyasr_version": 9,
         "model": pk["model"], "languages": pk["languages"], "default_language": pk.get("default_language", pk["languages"][0]),
         "asr_file": pk["asr_file"], "vad_file": pk["vad_file"], "word_timing": "native", "decode": pk["decode"]}
    d.update(over)
    return (json.dumps(d, indent=1, ensure_ascii=False) + "\n").encode()


def model_files(cache, pk, desc=None):
    files = {f["name"]: open(os.path.join(cache, pk["package_id"], f["name"]), "rb").read() for f in pk["files"]}
    files[DESCRIPTOR] = desc or descriptor(pk)
    files["PROVENANCE.json"] = (json.dumps({"model": pk["model"], "source": pk["source"], "license_declared": pk["license_declared"],
                                            "files": pk["files"], "redistribution": "NOT AUTHORISED (G11): test acquisition only"},
                                           indent=1, ensure_ascii=False) + "\n").encode()
    return files


def model_manifest(pk, files, archive, src):
    return manifest(pk["package_id"], pk["package_version"], "asr-model", "model", pk["model"], "LicenseRef-model-weights-unapproved",
                    files, {"description": f"asr@1 model pack ({pk['role']}) for engine tinyasr {LOCK['engine']['revision']}",
                            "locales": ["fa"], "dependencies": [{"id": MODULE_ID, "version": ">=1.0.0"}],
                            "source": {"upstream": pk["source"], "blueberry": {"repository": src["repository"],
                                                                               "revision": MODEL_ISSUE_REVISION}},
                            "provenance": {"files": pk["files"], "license_declared": pk["license_declared"],
                                           "redistribution": "not authorised; engineering test acquisition only"}}, archive)


def build(a):
    out = os.path.abspath(a.out)
    if os.path.exists(out):
        shutil.rmtree(out)
    store = os.path.join(out, "store")
    src = {"repository": "https://github.com/hassan-anari/Blueberry", "revision": a.source_sha}
    prov = {"builder": "GitHub Actions windows-2025 (Rust MSVC, static CRT)", "run": a.run_url, "signing": "test fixture keys (engineering only)"}
    sizes = {"packages": {}}
    # module package: the issued artifact (verified) or a build of a NOT yet issued version
    if a.module_package:
        sizes["packages"][MODULE_ID] = take_issued_module(a.module_package, out, store)
    else:
        sizes["packages"][MODULE_ID], sizes["module_dll_bytes"] = build_module(a, out, store, src, prov)
    # model packages
    for pk in LOCK["packs"]:
        files = model_files(a.cache, pk)
        arch = zip_payload(files)
        sizes["packages"][pk["package_id"]] = emit_package(out, store, model_manifest(pk, files, arch, src), files, arch)
        sizes["packages"][pk["package_id"]]["role"] = pk["role"]
    finish(a, out, store, src, sizes)


def take_issued_module(d, out, store):
    """copy the ISSUED module.asr package (e.g. artifact 16425675775) after verifying it byte for byte against
    MODULE_ISSUED and its own signed inventory; the store image is written from the verified bytes"""
    key = f"{MODULE_ID}@{MODULE_VERSION}"
    iss = MODULE_ISSUED[key]
    base = os.path.join(d, f"{MODULE_ID}-{MODULE_VERSION}")
    mbytes, sig, arch = (open(base + x, "rb").read() for x in (".manifest.json", ".manifest.json.sig", ".zip"))
    if (sha256(mbytes), sha256(sig), sha256(arch)) != (iss["manifest_sha256"], iss["sig_sha256"], iss["archive_sha256"]):
        raise SystemExit(f"{key}: the given package is not the issued identity")
    kid, seed = KEYS["native"]
    env = json.loads(sig)
    if env["key_id"] != kid or not ed25519_ref.verify(ed25519_ref.public_key(seed), DOMAIN + b"\n" + mbytes, bytes.fromhex(env["sig"])):
        raise SystemExit(f"{key}: signature does not verify")
    m = json.loads(mbytes)
    with zipfile.ZipFile(io.BytesIO(arch)) as z:
        files = {n: z.read(n) for n in z.namelist()}
    inv = {f["path"]: f for f in m["files"]}
    if set(inv) != set(files) or any(sha256(b) != inv[p]["sha256"] or len(b) != inv[p]["bytes"] for p, b in files.items()):
        raise SystemExit(f"{key}: payload differs from the signed inventory")
    if sha256(files[m["entry"]]) != iss["entry_sha256"]:
        raise SystemExit(f"{key}: entry differs from the issued bb_asr.dll")
    od = os.path.join(out, "packages", MODULE_ID)
    os.makedirs(od, exist_ok=True)
    for x, b in ((".manifest.json", mbytes), (".manifest.json.sig", sig), (".zip", arch)):
        open(os.path.join(od, f"{MODULE_ID}-{MODULE_VERSION}{x}"), "wb").write(b)
    sd = os.path.join(store, "store", MODULE_ID, MODULE_VERSION)
    os.makedirs(os.path.join(sd, "payload"), exist_ok=True)
    open(os.path.join(sd, "manifest.json"), "wb").write(mbytes)
    open(os.path.join(sd, "manifest.sig"), "wb").write(sig)
    for rel, data in files.items():
        p = os.path.join(sd, "payload", rel)
        os.makedirs(os.path.dirname(p), exist_ok=True)
        open(p, "wb").write(data)
    print(f"{key}: issued artifact verified (manifest {iss['manifest_sha256']}, bb_asr.dll {iss['entry_sha256']})")
    return {"id": MODULE_ID, "version": MODULE_VERSION, "archive_bytes": len(arch), "archive_sha256": sha256(arch),
            "installed_bytes": m["archive"]["unpacked_bytes"], "manifest_sha256": sha256(mbytes), "files": len(files),
            "issued": True}


def build_module(a, out, store, src, prov):
    version = a.module_version or MODULE_VERSION
    em = json.load(open(os.path.join(HERE, "engine_manifest.json"), encoding="utf-8"))
    if version != MODULE_VERSION:
        em["version"] = version
    dll = open(a.module, "rb").read()
    mod = {"bb_asr.dll": dll, "engine.manifest.json": (json.dumps(em, indent=1) + "\n").encode(),  # 1.5.0 pm (N-12) name
           "licenses/NOTICE.txt": open(os.path.join(HERE, "NOTICE-module.txt"), "rb").read(),
           "licenses/LICENSE-GPL-3.0.txt": open(os.path.join(HERE, "..", "_deps", "tinyasr", "LICENSE"), "rb").read()}
    arch = zip_payload(mod)
    m = manifest(MODULE_ID, version, "native_module", "native", "Blueberry Persian ASR engine (tinyasr)", "GPL-3.0-or-later",
                 mod, {"description": "asr@1 (bbf_asr_v1): describe, list_models, transcribe over host PCM. Optional; inactive until N-12/CR-002.",
                       "module_abi": 1, "entry": "bb_asr.dll", "capabilities": ["asr@1"], "locales": ["any"],
                       "source": src, "provenance": prov}, arch)
    return emit_package(out, store, m, mod, arch), len(dll)


def finish(a, out, store, src, sizes):
    if a.test_store:
        test_packs(a.cache, store, src)
    for cls, (kid, seed) in KEYS.items():
        sizes.setdefault("test_keys", []).append({"key_id": kid, "public_key_hex": ed25519_ref.public_key(seed).hex(), "allow": cls})
    json.dump({"keys": sizes["test_keys"], "note": "fixture keys derived from public seeds; refused by every production build (F-04)"},
              open(os.path.join(out, "test-trust.json"), "w"), indent=1)
    json.dump(sizes, open(os.path.join(out, "SIZES.json"), "w"), indent=1)
    with open(os.path.join(out, "SHA256SUMS.txt"), "w") as s:
        for r, _, fs in sorted(os.walk(os.path.join(out, "packages"))):
            for f in sorted(fs):
                pth = os.path.join(r, f)
                s.write(f"{file_sha256(pth)}  {os.path.relpath(pth, out).replace(os.sep, '/')}\n")
    print(json.dumps(sizes, indent=1))


def test_packs(cache, store, src):
    """Deliberately broken packs for negative tests. Each is an installed-store image as the package manager would leave
    it, then damaged the way a disk, an interrupted copy or a wrong pack would."""
    base = LOCK["packs"][0]
    good = model_files(cache, base)

    def put(pid, files, desc=None, after=None):
        pk = dict(base, package_id=pid, package_version="0.0.1", role="test")
        f2 = dict(files)
        if desc is not None:
            f2[DESCRIPTOR] = desc
        arch = b"PK-not-built-for-test-packs"
        m = model_manifest(pk, f2, arch, src)
        emit_package(None, store, m, f2, arch)
        if after:
            after(os.path.join(store, "store", pid, "0.0.1", "payload"))

    put("bb.asr.test.other-engine", good, descriptor(base, engine="vosk"))
    put("bb.asr.test.future-abi", good, descriptor(base, engine_abi=2))
    put("bb.asr.test.lang-mismatch", good, descriptor(base, languages=["ar"], default_language="ar"))

    def flip(d):
        p = os.path.join(d, base["asr_file"])
        b = bytearray(open(p, "rb").read())
        b[len(b) // 2] ^= 0xFF
        open(p, "wb").write(bytes(b))
    put("bb.asr.test.flipped", good, after=flip)

    def trunc(d):
        p = os.path.join(d, base["asr_file"])
        b = open(p, "rb").read()
        open(p, "wb").write(b[: len(b) // 3])
    put("bb.asr.test.truncated", good, after=trunc)
    put("bb.asr.test.missing-vad", good, after=lambda d: os.remove(os.path.join(d, base["vad_file"])))
    garbage = dict(good)
    garbage[base["asr_file"]] = hashlib.sha256(b"x").digest() * 2048  # 64 KiB, hash-consistent with its manifest
    put("bb.asr.test.garbage", garbage)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("cmd", choices=["fetch", "build"])
    ap.add_argument("--cache", required=True)
    ap.add_argument("--module")
    ap.add_argument("--out")
    ap.add_argument("--source-sha", default="unknown")
    ap.add_argument("--run-url", default="")
    ap.add_argument("--test-store", action="store_true")
    ap.add_argument("--module-package", help="directory holding the ISSUED module.asr package (never rebuilt)")
    ap.add_argument("--module-version", help="version for a newly built module (must not be an issued one)")
    a = ap.parse_args()
    if a.cmd == "fetch":
        fetch(a.cache)
    else:
        build(a)


if __name__ == "__main__":
    main()
