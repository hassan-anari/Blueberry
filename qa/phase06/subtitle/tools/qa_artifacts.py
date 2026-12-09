"""PH06-I-QA01 (QA-owned): verify the EXACT reviewed artifact and stage its packages without rebuilding anything.

  qa_artifacts.py verify ARTIFACT_ZIP WORK            -> WORK/artifact/ (extracted), WORK/import/ (offline-import dir),
                                                        WORK/stage/store/<id>/1.0.0/payload/ (store layout),
                                                        WORK/templates/ (template pack for qa_cases.py),
                                                        WORK/artifact_check.txt (PASS/FAIL lines), exit 1 on any FAIL

Frozen inputs (PR #51 TEST_EVIDENCE.md section 1/3, run 48362910337, artifact 16314436363) are pinned below. The
ed25519 signature of every package manifest is verified with an independent RFC 8032 implementation (no code from
engines/subtitle/packaging). Nothing here builds, signs or modifies a package.
"""
import hashlib
import json
import os
import shutil
import sys
import zipfile

EXPECT = {
    "artifact_zip": "58a0e8fd006d769e3983a898b61634028ebb76c20836c553c97913787b80ebeb",
    "source_sha": "9e4c1d3f8f017f699bd9bb7088b4d1c106c4dc5b",
    "files": {   # path inside the artifact -> sha256 (TEST_EVIDENCE section 3 + evidence/ci-48362910337-final/SHA256SUMS.txt)
        "dist/packages/bb.subtitle-1.0.0.zip": "de401db995801c604492c266d0658c3f534877dfb6a20c997f31f8196ba2037a",
        "dist/packages/bb.subtitle-1.0.0.manifest.json": "04eea22570e2cae6a41c2c92df0d32771a66a0a638e2eb5e20e2bcf4d16b4ccf",
        "dist/packages/bb.subtitle-1.0.0.manifest.json.sig": "7b865727291cf4eef385d65addc9eb3ab9392c1ca908f805eb906657540296ad",
        "dist/packages/font.base-1.0.0.zip": "6a8db242ca1a9163263ace6a044e36a44bef5c949b41e825391012696b2faa61",
        "dist/packages/font.base-1.0.0.manifest.json": "0993ecd5567fa1cab7ec78bba1690c9bad04d50473466776f3652acd547c9ff3",
        "dist/packages/font.base-1.0.0.manifest.json.sig": "d5e4db92eb58676e02d0f97cb1544cd79acfdada59411b0d7b384b7ebf9a747a",
        "dist/packages/bb.tpl.core-1.0.0.zip": "e34e7d08c07fb177e8ade83a1ed1ca55b8c1879d64eb1016a4407e39c3995fc4",
        "dist/packages/bb.tpl.core-1.0.0.manifest.json": "e3a06a25001244317918fef3344483004ac248ba2c92d48fdd878f2cf204fcc3",
        "dist/packages/bb.tpl.core-1.0.0.manifest.json.sig": "4ce404d2a90ba6fd82495b00d3b532964308670243113497c403c011f04a4a94",
        "dist/bbsub_harness.exe": "72f833e42d41929dd7354f6c5390a3ad7b3b85e44353af9747a62cee05a4e337",
    },
    "dll": "9a43e0316e41bb7088fd38c9c4df432cd1a8574edd5a6d0874c149df970e887b",
    "dll_bytes": 2814579,
}
VER = {"bb.subtitle": "1.0.0", "font.base": "1.0.0", "bb.tpl.core": "1.0.0"}
LABEL = "artifact 16314436363"
# PH06-I-QA02: QA_TARGET=<json> retargets the same checks to another exact artifact (delta/TARGET_I02.json); unset = PH06-I01.
if os.environ.get("QA_TARGET"):
    _T = json.load(open(os.environ["QA_TARGET"], encoding="utf-8"))
    EXPECT = {k: _T[k] for k in ("artifact_zip", "source_sha", "files", "dll", "dll_bytes")}
    VER = _T["versions"]
    LABEL = "artifact %s" % _T["artifact_id"]
PKGS = ["bb.subtitle", "font.base", "bb.tpl.core"]
DOMAIN = b"blueberry.package-manifest.v1"

# ------------------------------------------------------------------ RFC 8032 Ed25519 verification (QA-written)
P = 2 ** 255 - 19
L = 2 ** 252 + 27742317777372353535851937790883648493
D = -121665 * pow(121666, P - 2, P) % P
I = pow(2, (P - 1) // 4, P)


def _xrecover(y, sign):
    xx = (y * y - 1) * pow(D * y * y + 1, P - 2, P) % P
    x = pow(xx, (P + 3) // 8, P)
    if (x * x - xx) % P:
        x = x * I % P
    if (x * x - xx) % P:
        raise ValueError("not a point")
    if x & 1 != sign:
        x = P - x
    return x


def _add(a, b):
    x1, y1, z1, t1 = a
    x2, y2, z2, t2 = b
    A = (y1 - x1) * (y2 - x2) % P
    B = (y1 + x1) * (y2 + x2) % P
    C = 2 * t1 * t2 * D % P
    Dd = 2 * z1 * z2 % P
    E, F, G, H = B - A, Dd - C, Dd + C, B + A
    return (E * F % P, G * H % P, F * G % P, E * H % P)


def _mul(s, pt):
    q = (0, 1, 1, 0)
    while s:
        if s & 1:
            q = _add(q, pt)
        pt = _add(pt, pt)
        s >>= 1
    return q


def _dec(b):
    y = int.from_bytes(b, "little")
    sign = y >> 255
    y &= (1 << 255) - 1
    if y >= P:
        raise ValueError("bad y")
    x = _xrecover(y, sign)
    return (x, y, 1, x * y % P)


def _enc(pt):
    x, y, z, _ = pt
    zi = pow(z, P - 2, P)
    x, y = x * zi % P, y * zi % P
    return (y | ((x & 1) << 255)).to_bytes(32, "little")


_BY = 4 * pow(5, P - 2, P) % P
BASE = (_xrecover(_BY, 0), _BY, 1, _xrecover(_BY, 0) * _BY % P)


def ed25519_verify(pub, msg, sig):
    if len(pub) != 32 or len(sig) != 64:
        return False
    try:
        A = _dec(pub)
        Rp = _dec(sig[:32])
    except ValueError:
        return False
    s = int.from_bytes(sig[32:], "little")
    if s >= L:
        return False
    h = int.from_bytes(hashlib.sha512(sig[:32] + pub + msg).digest(), "little") % L
    return _enc(_mul(s, BASE)) == _enc(_add(Rp, _mul(h, A)))


def _selftest():   # RFC 8032 section 7.1, TEST 1 and TEST 2
    pk = bytes.fromhex("d75a980182b10ab7d54bfed3c964073a0ee172f3daa62325af021a68f707511a")
    sg = bytes.fromhex("e5564300c360ac729086e2cc806e828a84877f1eb8e5d974d873e065224901555fb8821590a33bacc61e39701cf9b46bd25bf5f0595bbe24655141438e7a100b")
    assert ed25519_verify(pk, b"", sg)
    pk2 = bytes.fromhex("3d4017c3e843895a92b70aa74d1b7ebc9c982ccf2ec4968cc0cd55f12af4660c")
    sg2 = bytes.fromhex("92a009a9f0d4cab8720e820b5f642540a2b27b5416503f8fb3762223ebdb69da085ac1e43e15996e458f3613d0f11d8c387b2eaeb4302aeeb00d291612bb0c00")
    assert ed25519_verify(pk2, b"\x72", sg2)
    assert not ed25519_verify(pk2, b"\x73", sg2)


# ------------------------------------------------------------------
def sha(b):
    return hashlib.sha256(b).hexdigest()


def verify(art_zip, work):
    lines, fails = [], [0]

    def rec(okk, what, detail=""):
        lines.append("%s %s%s" % ("PASS" if okk else "FAIL", what, (" :: " + str(detail)) if detail not in (None, "") else ""))
        if not okk:
            fails[0] += 1
        print(lines[-1])
        return okk

    _selftest()
    rec(True, "A00 independent Ed25519 verifier passes RFC 8032 vectors")
    zb = open(art_zip, "rb").read()
    rec(sha(zb) == EXPECT["artifact_zip"], "A01 artifact zip SHA-256 equals the pinned value (%s)" % LABEL, "%s (%d B)" % (sha(zb), len(zb)))
    art = os.path.join(work, "artifact")
    shutil.rmtree(art, ignore_errors=True)
    with zipfile.ZipFile(art_zip) as z:
        for n in z.namelist():
            if n.startswith("/") or ".." in n.replace("\\", "/").split("/"):
                rec(False, "A02 artifact member path safe", n)
                return 1
        z.extractall(art)
    for rel, h in sorted(EXPECT["files"].items()):
        p = os.path.join(art, rel)
        got = sha(open(p, "rb").read()) if os.path.exists(p) else "missing"
        rec(got == h, "A03 %s" % rel, got)
    # embedded evidence agrees with the pinned values
    ev = os.path.join(art, "evidence", "artifact_sha256.txt")
    if os.path.exists(ev):
        t = open(ev, encoding="utf-8").read()
        rec(EXPECT["dll"] in t and EXPECT["files"]["dist/packages/bb.subtitle-%s.zip" % VER["bb.subtitle"]] in t, "A04 artifact's own evidence/artifact_sha256.txt lists the same DLL and package hashes")
    st = os.path.join(art, "evidence", "step_outcomes.txt")
    if os.path.exists(st):
        t = open(st, encoding="utf-8").read()
        rec("=failure" not in t and t.count("=success") >= 5, "A05 author run step outcomes all success", t.replace("\n", " ").strip())
    tc = os.path.join(art, "evidence", "toolchain.txt")
    if os.path.exists(tc):
        t = open(tc, encoding="utf-8").read()
        rec("source_sha=" + EXPECT["source_sha"] in t, "A06 artifact built from the exact executable source", [l for l in t.splitlines() if l.startswith("source_sha")][:1])
    key = load_json(os.path.join(art, "evidence", "test_key.json"))
    rec(key is not None and str(key.get("key_id", "")).startswith("test-"), "A07 signing key is the fixture test key (test-*)", key and key.get("key_id"))
    imp = os.path.join(work, "import")
    shutil.rmtree(imp, ignore_errors=True)
    shutil.copytree(os.path.join(art, "dist", "packages"), imp)
    if key:
        shutil.copy(os.path.join(art, "evidence", "test_key.json"), os.path.join(work, "test_key.json"))
    store = os.path.join(work, "stage", "store")
    shutil.rmtree(os.path.join(work, "stage"), ignore_errors=True)
    for pid in PKGS:
        mb = open(os.path.join(imp, "%s-%s.manifest.json" % (pid, VER[pid])), "rb").read()
        sg = load_json(os.path.join(imp, "%s-%s.manifest.json.sig" % (pid, VER[pid]))) or {}
        good = key is not None and sg.get("key_id") == key.get("key_id") and ed25519_verify(bytes.fromhex(key["public_key"]), DOMAIN + b"\n" + mb, bytes.fromhex(sg.get("sig", "")))
        rec(good, "A08 %s manifest Ed25519 signature (independent verifier, domain-separated)" % pid, sg.get("key_id"))
        man = json.loads(mb)
        zp = os.path.join(imp, "%s-%s.zip" % (pid, VER[pid]))
        zbytes = open(zp, "rb").read()
        arch = man.get("archive") or {}
        rec(arch.get("sha256") == sha(zbytes) and arch.get("bytes") == len(zbytes), "A09 %s archive SHA-256/size match the signed manifest" % pid, "%s %d" % (sha(zbytes)[:16], len(zbytes)))
        dst = os.path.join(store, pid, VER[pid], "payload")
        os.makedirs(dst, exist_ok=True)
        with zipfile.ZipFile(zp) as z:
            names = z.namelist()
            bad = [n for n in names if n.startswith("/") or ".." in n.split("/") or ":" in n]
            rec(not bad, "A10 %s archive member names safe" % pid, bad[:3])
            z.extractall(dst)
        inv = man.get("files") or man.get("inventory") or []
        if isinstance(inv, dict):
            inv = [dict(path=k, **(v if isinstance(v, dict) else {"sha256": v})) for k, v in inv.items()]
        mism = []
        for f in inv:
            p = os.path.join(dst, f.get("path", ""))
            if not os.path.exists(p) or sha(open(p, "rb").read()) != f.get("sha256"):
                mism.append(f.get("path"))
        rec(inv and not mism and len(inv) == len([n for n in names if not n.endswith("/")]), "A11 %s every archive file matches the signed inventory" % pid,
            "%d files, mismatches %s" % (len(inv), mism[:3]))
    dll = os.path.join(store, "bb.subtitle", VER["bb.subtitle"], "payload", "bb_subtitle.dll")
    db = open(dll, "rb").read() if os.path.exists(dll) else b""
    rec(sha(db) == EXPECT["dll"] and len(db) == EXPECT["dll_bytes"], "A12 bb_subtitle.dll in the package is the reviewed DLL", "%s %d B" % (sha(db), len(db)))
    rec(EXPECT["source_sha"].encode() in db, "A13 DLL embeds the executable source SHA (BBS_SOURCE_SHA)", EXPECT["source_sha"])
    tp = os.path.join(store, "bb.tpl.core", VER["bb.tpl.core"], "payload")
    n = sum(len(v) for _, _, v in os.walk(os.path.join(tp, "templates")))
    rec(n == 13, "A14 bb.tpl.core carries 13 template.json files", n)
    with open(os.path.join(work, "artifact_check.txt"), "w", encoding="utf-8") as f:
        f.write("\n".join(lines) + "\nRESULT fail=%d\n" % fails[0])
    return 1 if fails[0] else 0


def load_json(p):
    try:
        return json.load(open(p, encoding="utf-8"))
    except Exception:
        return None


if __name__ == "__main__":
    if len(sys.argv) == 2 and sys.argv[1] == "selftest":
        _selftest()
        print("ed25519 selftest ok")
        sys.exit(0)
    if len(sys.argv) != 4 or sys.argv[1] != "verify":
        print(__doc__)
        sys.exit(2)
    sys.exit(verify(sys.argv[2], sys.argv[3]))
