#!/usr/bin/env python3
"""PH06-GH-R03 issuance guard: no package version may exist with bytes other than its ISSUED identity.

    check_issued.py --pins tests/pins.json --dist DIST [--dist DIST2 ...] [--out REPORT.json]
    check_issued.py --pins tests/pins.json --selftest DIR

For every DIST/packages/<id>/<id>-<version>.manifest.json (and the ASR delivery layout <id>/<id>-<version>...):
  * (id, version) registered in pins.json "issued": manifest, signature and archive SHA-256 must equal the issued values,
    the signature must verify with the pinned test key of the package's class, and the archive must equal the signed
    manifest's archive record. Anything else is REFUSED (exit 1): same version, different bytes.
  * (id, version) not registered: REFUSED as unissued, except a version below the issued one that is an accepted
    historical identity listed in pins.json "packages" (byte-checked there).
--selftest writes, under DIR, a same-version conflicting copy of one issued package (manifest description changed and
validly re-signed with the public test seed) and must see it refused, then the untouched copy accepted.
"""
import argparse, glob, hashlib, json, os, shutil, sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.abspath(os.path.join(HERE, "..", "..", ".."))
sys.path.insert(0, os.path.join(REPO, "engines", "asr", "packaging"))
import ed25519_ref  # noqa: E402

DOMAIN = b"blueberry.package-manifest.v1"
SEEDS = {"test-g-media-native": b"blueberry.test-fixture.g-media.native.v1 (public seed, test signing only)",
         "test-h-asr-native": b"blueberry.test-fixture.h-asr.native.v1 (public seed, test signing only)",
         "test-h-asr-model": b"blueberry.test-fixture.h-asr.model.v1 (public seed, test signing only)"}


def sha(b):
    return hashlib.sha256(b).hexdigest()


def find(dists):
    out = []
    for d in dists:
        for m in sorted(glob.glob(os.path.join(d, "**", "*.manifest.json"), recursive=True)):
            if os.sep + "store" + os.sep in m:
                continue
            out.append(m)
    return out


def check(pins, dists):
    keys = {k["key_id"]: k["public_key_hex"] for k in pins["test_keys"]}
    issued = {(p["id"], p["version"]): p for p in pins["issued"]["packages"]}
    accepted = {(p["id"], p["version"]): p for p in pins["packages"]}
    rows, bad = [], 0
    for mp in find(dists):
        mb = open(mp, "rb").read()
        m = json.loads(mb)
        key = (m["id"], m["version"])
        base = mp[: -len(".manifest.json")]
        sb = open(base + ".manifest.json.sig", "rb").read()
        zb = open(base + ".zip", "rb").read() if os.path.exists(base + ".zip") else None
        env = json.loads(sb)
        sig_ok = env.get("key_id") in keys and ed25519_ref.verify(bytes.fromhex(keys[env["key_id"]]), DOMAIN + b"\n" + mb,
                                                                  bytes.fromhex(env["sig"]))
        arch_ok = zb is not None and sha(zb) == m["archive"]["sha256"] and len(zb) == m["archive"]["bytes"]
        row = {"id": m["id"], "version": m["version"], "path": os.path.relpath(mp), "manifest_sha256": sha(mb), "sig_sha256": sha(sb),
               "archive_sha256": sha(zb) if zb else None, "signature_valid": sig_ok, "archive_matches_manifest": arch_ok}
        if key in issued:
            p = issued[key]
            same = sha(mb) == p["manifest_sha256"] and sha(sb) == p["sig_sha256"] and zb is not None and sha(zb) == p["archive_sha256"]
            row["verdict"] = "ISSUED" if same and sig_ok and arch_ok else "REFUSED: same version, bytes differ from the issued identity"
        elif key in accepted:
            p = accepted[key]
            same = sha(mb) == p["manifest_sha256"] and sha(sb) == p["sig_sha256"] and zb is not None and sha(zb) == p["archive_sha256"]
            row["verdict"] = "ACCEPTED-HISTORICAL" if same and sig_ok and arch_ok else "REFUSED: differs from the accepted historical identity"
        else:
            row["verdict"] = "REFUSED: version not issued"
        bad += not row["verdict"].startswith(("ISSUED", "ACCEPTED"))
        rows.append(row)
        print(f"{row['verdict'][:60]:<60} {m['id']}@{m['version']} manifest {sha(mb)}")
    return rows, bad


def selftest(pins, d):
    shutil.rmtree(d, ignore_errors=True)
    src = os.path.join(d, "src")
    # a synthetic issued package: build one, register it in a private copy of the pins, then a validly re-signed
    # same-version variant must be refused (the real issued packages need the CI artifacts; this proves the rule)
    kid = "test-g-media-native"
    seed = hashlib.sha256(SEEDS[kid]).digest()
    zb = b"PK\x05\x06" + b"\0" * 18   # empty zip
    def pkg(root, desc):
        m = {"schema": 1, "id": "bb.selftest.pkg", "version": "1.0.0", "kind": "native_module", "description": desc,
             "archive": {"url": "bb.selftest.pkg-1.0.0.zip", "sha256": sha(zb), "bytes": len(zb), "unpacked_bytes": 0}, "files": []}
        mb = (json.dumps(m, indent=1) + "\n").encode()
        sb = (json.dumps({"alg": "ed25519", "key_id": kid, "sig": ed25519_ref.sign(seed, DOMAIN + b"\n" + mb).hex()}) + "\n").encode()
        od = os.path.join(root, "packages", "bb.selftest.pkg")
        os.makedirs(od, exist_ok=True)
        open(os.path.join(od, "bb.selftest.pkg-1.0.0.manifest.json"), "wb").write(mb)
        open(os.path.join(od, "bb.selftest.pkg-1.0.0.manifest.json.sig"), "wb").write(sb)
        open(os.path.join(od, "bb.selftest.pkg-1.0.0.zip"), "wb").write(zb)
        return sha(mb), sha(sb)
    msha, ssha = pkg(src, "issued bytes")
    p2 = json.loads(json.dumps(pins))
    p2["issued"]["packages"].append({"id": "bb.selftest.pkg", "version": "1.0.0", "manifest_sha256": msha, "sig_sha256": ssha,
                                     "archive_sha256": sha(zb)})
    r1, b1 = check(p2, [src])
    conf = os.path.join(d, "conflict")
    pkg(conf, "same version, different signed bytes")
    r2, b2 = check(p2, [conf])
    unreg = os.path.join(d, "unregistered")
    pkg(unreg, "issued bytes")
    p3 = json.loads(json.dumps(pins))
    r3, b3 = check(p3, [unreg])
    ok = b1 == 0 and b2 == 1 and b3 == 1 and r2[0]["signature_valid"]
    print(f"selftest: issued accepted={b1 == 0}, validly signed same-version conflict refused={b2 == 1}, unissued refused={b3 == 1}"
          f" -> {'PASS' if ok else 'FAIL'}")
    return ok, {"issued": r1, "conflict": r2, "unissued": r3}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--pins", required=True)
    ap.add_argument("--dist", action="append", default=[])
    ap.add_argument("--out")
    ap.add_argument("--selftest")
    a = ap.parse_args()
    pins = json.load(open(a.pins, encoding="utf-8"))
    if a.selftest:
        ok, rep = selftest(pins, a.selftest)
        if a.out:
            json.dump(rep, open(a.out, "w"), indent=1)
        sys.exit(0 if ok else 1)
    rows, bad = check(pins, a.dist)
    if a.out:
        json.dump({"packages": rows, "refused": bad}, open(a.out, "w"), indent=1)
    print(f"check_issued: {len(rows)} packages, {bad} refused")
    sys.exit(1 if bad or not rows else 0)


if __name__ == "__main__":
    main()
