#!/usr/bin/env python3
"""PH05-M-QA01 DIAGNOSTIC ONLY: re-sign the canonical asset-pack manifests after removing the one key the frozen
package-manifest schema 1 does not allow ("pack_identity_sha256"), with the same publicly derivable TEST key the author's
package.py uses ("test-director-ci", fixed seed). The archives are copied unchanged. The output is NOT a canonical
package and must never be published; it only lets qa_dir_pm.c show what the real package manager and the engine do next.
    python qa_resign.py SRC_DIR OUT_DIR REPO_ROOT [HIST_OUT_DIR]

PH05-M02 targeted validation copy (CORRECTIONS.md C-04):
  * asset packs 1.0.1: the canonical manifests no longer carry a top-level "pack_identity_sha256" (F2), so no re-signed
    asset variant is produced when the key is absent; the script reports that and writes nothing for them.
  * HIST_OUT_DIR (optional): a QA diagnostic bb.director 0.5.2 whose archive has DIFFERENT BYTES (same entries, a zip
    comment added) and whose manifest is validly signed with the same public test key. It replaces the superseded 8912a46
    bb.director 0.5.0 as the PM08 negative control (same id@version, different bytes), because no superseded build of
    0.5.2 exists. It is never canonical and never published."""
import hashlib, io, json, os, shutil, sys, zipfile
src, out, repo = sys.argv[1:4]
hist_out = sys.argv[4] if len(sys.argv) > 4 else None
sys.path.insert(0, os.path.join(repo, "tools", "director"))
from ed25519_test import keypair_from_seed, sign, verify  # author's RFC 8032 implementation (tooling reuse, declared)
SEED = hashlib.sha256(b"blueberry phase05 director CI test key (never trusted in production)").digest()
DOMAIN = b"blueberry.package-manifest.v1\n"
PACK_VER, DIR_VER = "1.0.1", "0.5.2"
sk, pk = keypair_from_seed(SEED)
assert pk.hex() == "93f18842e485e68041a5f1bde914f98daf8396b5f305f7a9d8ce17109a037e00", pk.hex()
os.makedirs(out, exist_ok=True)


def signed(mb):
    return json.dumps({"alg": "ed25519", "key_id": "test-director-ci", "sig": sign(sk, pk, DOMAIN + mb).hex()}) + "\n"


for pid in ("bb.materials.core", "bb.assets.interior"):
    mb = open(os.path.join(src, f"{pid}-{PACK_VER}.manifest.json"), "rb").read()
    sig = json.load(open(os.path.join(src, f"{pid}-{PACK_VER}.manifest.json.sig")))
    print(pid, PACK_VER, "canonical signature verifies:", verify(pk, DOMAIN + mb, bytes.fromhex(sig["sig"])))
    m = json.loads(mb)
    if "pack_identity_sha256" not in m:
        print(f"  {pid} {PACK_VER}: no top-level pack_identity_sha256 (identity in provenance: "
              f"{m.get('provenance', {}).get('pack_identity_sha256')}); no re-signed variant needed")
        continue
    m.pop("pack_identity_sha256", None)
    nb = (json.dumps(m, indent=1, ensure_ascii=False) + "\n").encode("utf-8")
    open(os.path.join(out, f"{pid}-{PACK_VER}.manifest.json"), "wb").write(nb)
    open(os.path.join(out, f"{pid}-{PACK_VER}.manifest.json.sig"), "w").write(signed(nb))
    shutil.copy(os.path.join(src, f"{pid}-{PACK_VER}.zip"), out)

if hist_out:
    os.makedirs(hist_out, exist_ok=True)
    base = f"bb.director-{DIR_VER}"
    mb = open(os.path.join(src, f"{base}.manifest.json"), "rb").read()
    sig = json.load(open(os.path.join(src, f"{base}.manifest.json.sig")))
    print(base, "canonical signature verifies:", verify(pk, DOMAIN + mb, bytes.fromhex(sig["sig"])))
    zin = zipfile.ZipFile(os.path.join(src, f"{base}.zip"))
    buf = io.BytesIO()
    with zipfile.ZipFile(buf, "w", zipfile.ZIP_DEFLATED) as zo:
        for i in zin.infolist():
            zo.writestr(i, zin.read(i.filename))
        zo.comment = b"PH05-M02 QA diagnostic: same payload, different archive bytes (never canonical)"
    zb = buf.getvalue()
    m = json.loads(mb)
    canon_sha = m["archive"]["sha256"]
    m["archive"]["sha256"] = hashlib.sha256(zb).hexdigest(); m["archive"]["bytes"] = len(zb)
    m.setdefault("provenance", {})["qa_diagnostic"] = "not canonical; different archive bytes for the PM08 negative control"
    nb = (json.dumps(m, indent=1, ensure_ascii=False) + "\n").encode("utf-8")
    open(os.path.join(hist_out, f"{base}.zip"), "wb").write(zb)
    open(os.path.join(hist_out, f"{base}.manifest.json"), "wb").write(nb)
    open(os.path.join(hist_out, f"{base}.manifest.json.sig"), "w").write(signed(nb))
    print(f"  HIST variant {base}: archive {m['archive']['sha256']} (canonical {canon_sha}); payload entries identical")
    assert m["archive"]["sha256"] != canon_sha
