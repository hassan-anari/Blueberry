#!/usr/bin/env python3
"""Validates the Media Engine's real outputs against the accepted contract (G-MEDIA, PH06-G01).

    validate_outputs.py EVIDENCE_DIR DIST_DIR

Uses the repository's own contract tooling (tools/contracts/contractlib.py, the hash-pinned requirements) so the
rules are exactly the accepted ones:
  * every probe_*.json the Windows selftest produced  -> native/media.v1.json#/$defs/MediaInfo + semantic MediaInfo rules
  * engine_manifest.json                              -> native/engine.v1.json#/$defs/EngineManifest, x64 table_min_size
                                                         64, features inside the media@1 vocabulary, no operations
  * package manifests (schema 1) + detached signatures -> Ed25519 over domain||"\\n"||bytes with the fixture key;
                                                         archive hash/size/inventory re-checked from the ZIP
Exit 1 on any failure. Writes contract_validation.json into EVIDENCE_DIR.
"""
import glob, hashlib, json, os, sys, zipfile

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "tools", "contracts"))
sys.path.insert(0, os.path.join(ROOT, "engines", "media", "packaging"))
import contractlib  # noqa: E402
import ed25519_ref  # noqa: E402

ev, dist = sys.argv[1], sys.argv[2]
c = contractlib.Contract()
report, fails = {"probe": [], "engine_manifest": None, "packages": []}, 0


def errors_of(target, doc, semantic=None):
    v = c.ref_validator(target)
    errs = [f"{'/'.join(map(str, e.absolute_path))}: {e.message}" for e in v.iter_errors(doc)]
    if not errs and semantic:
        errs += contractlib.semantic_errors(semantic, doc)
    return errs


for f in sorted(glob.glob(os.path.join(ev, "probe_*.json"))):
    doc = json.load(open(f, encoding="utf-8"))
    errs = errors_of("native/media.v1.json#/$defs/MediaInfo", doc, "MediaInfo")
    blob = json.dumps(doc)
    if ":\\\\" in blob or "/home/" in blob or "\\\\Users" in blob or "fixtures" in blob:
        errs.append("absolute path leaked into MediaInfo")
    report["probe"].append({"file": os.path.basename(f), "errors": errs})
    fails += bool(errs)

ops = json.load(open(os.path.join(ROOT, "contracts", "v1", "schemas", "native", "operations.v1.json"), encoding="utf-8"))
vocab = set(ops["x-operations"]["media@1"]["features"])
em = json.load(open(os.path.join(ROOT, "engines", "media", "packaging", "engine_manifest.json"), encoding="utf-8"))
errs = errors_of("native/engine.v1.json#/$defs/EngineManifest", em)
pr = em["provides"][0]
if not (len(em["provides"]) == 1 and pr["id"] == "media@1" and pr["table_min_size"] == 64 and pr["table_abi"] == 1):
    errs.append("provides must be exactly media@1, table_abi 1, table_min_size 64 (x64 BBF_MEDIA_V1_MIN_SIZE)")
if not set(pr["features"]) <= vocab or pr["operations"] != []:
    errs.append("features outside the media@1 vocabulary or non-empty operations")
if em["module_abi"] != 1 or em["core_api"] != {"min": 1, "max": 1}:
    errs.append("module ABI / core API")
report["engine_manifest"] = errs
fails += bool(errs)

trust = json.load(open(os.path.join(dist, "test-trust.json")))
pub = bytes.fromhex(trust["public_key_hex"])
for mf in sorted(glob.glob(os.path.join(dist, "packages", "*", "*.manifest.json"))):
    errs = []
    mb = open(mf, "rb").read()
    m = json.loads(mb)
    env = json.load(open(mf + ".sig"))
    if env.get("alg") != "ed25519" or env.get("key_id") != trust["key_id"] or not env["key_id"].startswith("test-"):
        errs.append("signature envelope / fixture key id")
    elif not ed25519_ref.verify(pub, b"blueberry.package-manifest.v1\n" + mb, bytes.fromhex(env["sig"])):
        errs.append("signature does not verify")
    if ed25519_ref.verify(pub, b"blueberry.package-catalog.v1\n" + mb, bytes.fromhex(env["sig"])):
        errs.append("signature verifies under another domain (cross-protocol replay)")
    ap = os.path.join(os.path.dirname(mf), m["archive"]["url"])
    ab = open(ap, "rb").read()
    if hashlib.sha256(ab).hexdigest() != m["archive"]["sha256"] or len(ab) != m["archive"]["bytes"]:
        errs.append("archive hash/size")
    with zipfile.ZipFile(ap) as z:
        names = sorted(z.namelist())
        inv = {f["path"]: f for f in m["files"]}
        if names != sorted(inv):
            errs.append("archive entries != signed inventory")
        for n in names:
            d = z.read(n)
            if hashlib.sha256(d).hexdigest() != inv[n]["sha256"] or len(d) != inv[n]["bytes"]:
                errs.append(f"inventory mismatch {n}")
    if m["kind"] == "native_module":
        inner = json.loads(zipfile.ZipFile(ap).read("engine_manifest.json"))
        if inner != em:
            errs.append("packaged engine_manifest.json differs from the validated one")
        if m.get("capabilities") != ["media@1"]:
            errs.append("package capabilities")
    report["packages"].append({"id": m["id"], "version": m["version"], "errors": errs})
    fails += bool(errs)

report["result"] = "PASS" if fails == 0 else "FAIL"
json.dump(report, open(os.path.join(ev, "contract_validation.json"), "w"), indent=1)
print(json.dumps(report, indent=1))
sys.exit(1 if fails else 0)
