#!/usr/bin/env python3
"""PH05-M-QA01 DIAGNOSTIC ONLY: re-sign the canonical asset-pack manifests after removing the one key the frozen
package-manifest schema 1 does not allow ("pack_identity_sha256"), with the same publicly derivable TEST key the author's
package.py uses ("test-director-ci", fixed seed). The archives are copied unchanged. The output is NOT a canonical
package and must never be published; it only lets qa_dir_pm.c show what the real package manager and the engine do next.
    python qa_resign.py SRC_DIR OUT_DIR REPO_ROOT"""
import hashlib, json, os, shutil, sys
src, out, repo = sys.argv[1:4]
sys.path.insert(0, os.path.join(repo, "tools", "director"))
from ed25519_test import keypair_from_seed, sign, verify  # author's RFC 8032 implementation (tooling reuse, declared)
SEED = hashlib.sha256(b"blueberry phase05 director CI test key (never trusted in production)").digest()
DOMAIN = b"blueberry.package-manifest.v1\n"
sk, pk = keypair_from_seed(SEED)
assert pk.hex() == "93f18842e485e68041a5f1bde914f98daf8396b5f305f7a9d8ce17109a037e00", pk.hex()
os.makedirs(out, exist_ok=True)
for pid in ("bb.materials.core", "bb.assets.interior"):
    mb = open(os.path.join(src, f"{pid}-1.0.0.manifest.json"), "rb").read()
    sig = json.load(open(os.path.join(src, f"{pid}-1.0.0.manifest.json.sig")))
    print(pid, "canonical signature verifies:", verify(pk, DOMAIN + mb, bytes.fromhex(sig["sig"])))
    m = json.loads(mb); m.pop("pack_identity_sha256", None)
    nb = (json.dumps(m, indent=1, ensure_ascii=False) + "\n").encode("utf-8")
    open(os.path.join(out, f"{pid}-1.0.0.manifest.json"), "wb").write(nb)
    open(os.path.join(out, f"{pid}-1.0.0.manifest.json.sig"), "w").write(json.dumps({"alg": "ed25519", "key_id": "test-director-ci", "sig": sign(sk, pk, DOMAIN + nb).hex()}) + "\n")
    shutil.copy(os.path.join(src, f"{pid}-1.0.0.zip"), out)
mb = open(os.path.join(src, "..", "cpu", "bb.director-0.5.0.manifest.json"), "rb").read() if os.path.exists(os.path.join(src, "..", "cpu", "bb.director-0.5.0.manifest.json")) else None
