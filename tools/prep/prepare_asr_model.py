#!/usr/bin/env python3
"""PRV-R09 — application-managed LOCAL construction of an ISSUED ASR model package (no network, no signing).

    prepare_asr_model.py --cache DIR --out DIR --package ID@VERSION

Run by Blueberry's model preparation service (src/prep) inside its app-owned CPython runtime after the service has
downloaded and SHA-256-verified the pinned upstream files into --cache/<package id>/<file> (layout of
engines/asr/packaging/make_packages.py `fetch`). This script never downloads, never signs and never chooses a model:

  1. every cached file must equal its pin in engines/asr/packaging/models.lock.json (size + SHA-256), else REFUSED;
  2. the payload, archive and manifest are built by the UNCHANGED make_packages.py functions (model_files, zip_payload,
     model_manifest, issuance_guard);
  3. the rebuilt manifest bytes must equal the committed ISSUED signed manifest
     (integrations/media_asr/issued/<id>-<version>.manifest.json); anything else is REFUSED and nothing is written;
  4. --out receives <id>-<version>.zip plus the committed issued .manifest.json and .manifest.json.sig, the flat layout
     of bbf_pkg_import. The package manager then verifies signature, archive SHA-256 and every file again.

Zip entry host system: the issued archives were produced on Windows (zipfile create_system = 0). On Windows this script
changes nothing; elsewhere (CI fixtures on Linux) create_system is set to 0 so the same bytes result. Weights are never
committed, uploaded or published (G11): --out must lie outside any git work tree.
Progress lines for the service: "BBPREP <fraction> <stage>".
"""
import argparse, hashlib, json, os, sys, zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
ASR_PKG = os.path.join(ROOT, "engines", "asr", "packaging")
ISSUED = os.path.join(ROOT, "integrations", "media_asr", "issued")


def say(frac, stage):
    print(f"BBPREP {frac:.3f} {stage}", flush=True)


def refuse(msg):
    print(f"REFUSED: {msg}", flush=True)
    sys.exit(3)


def fsha(p):
    h = hashlib.sha256()
    with open(p, "rb") as f:
        for b in iter(lambda: f.read(1 << 20), b""):
            h.update(b)
    return h.hexdigest()


def in_git_tree(path):
    d = os.path.abspath(path)
    while True:
        if os.path.exists(os.path.join(d, ".git")):
            return d
        nd = os.path.dirname(d)
        if nd == d:
            return None
        d = nd


def windows_zip_host():
    """the issued archives carry create_system 0 (built on Windows); keep that on every host"""
    if getattr(zipfile.ZipInfo, "_bbprep_host0", False):
        return
    orig = zipfile.ZipInfo.__init__

    def init(self, *a, **k):
        orig(self, *a, **k)
        self.create_system = 0
    zipfile.ZipInfo.__init__ = init
    zipfile.ZipInfo._bbprep_host0 = True


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--cache", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--package", required=True, help="exact ID@VERSION of an issued model package")
    a = ap.parse_args()
    if "@" not in a.package:
        refuse("--package must be ID@VERSION")
    pid, ver = a.package.split("@", 1)
    if in_git_tree(a.out):
        refuse(f"{a.out} is inside a git work tree; model weights must never be committed")
    sys.path.insert(0, ASR_PKG)
    windows_zip_host()
    import make_packages as mp  # noqa: E402  (unchanged accepted packaging tooling)
    packs = [p for p in mp.LOCK["packs"] if p["package_id"] == pid and p["package_version"] == ver]
    if len(packs) != 1:
        refuse(f"{pid}@{ver} is not a pinned pack of models.lock.json (no substitution)")
    pk = packs[0]
    if f"{pid}@{ver}" not in mp.MODEL_ISSUED_MANIFEST_SHA256:
        refuse(f"{pid}@{ver} has no issued manifest identity")
    say(0.05, "verify")
    for f in pk["files"]:
        p = os.path.join(a.cache, pid, f["name"])
        if not os.path.isfile(p) or os.path.getsize(p) != f["bytes"] or fsha(p) != f["sha256"]:
            refuse(f"{f['name']} is missing or not its pinned bytes ({f['sha256']})")
    base = os.path.join(ISSUED, f"{pid}-{ver}.manifest.json")
    issued_m, issued_sig = open(base, "rb").read(), open(base + ".sig", "rb").read()
    if hashlib.sha256(issued_m).hexdigest() != mp.MODEL_ISSUED_MANIFEST_SHA256[f"{pid}@{ver}"]:
        refuse("the committed issued manifest does not match its recorded identity")
    say(0.25, "assemble")
    files = mp.model_files(a.cache, pk)
    arch = mp.zip_payload(files)
    src = {"repository": "https://github.com/hassan-anari/Blueberry", "revision": mp.MODEL_ISSUE_REVISION}
    m = mp.model_manifest(pk, files, arch, src)
    mbytes = (json.dumps(m, indent=1, ensure_ascii=False) + "\n").encode("utf-8")
    try:
        mp.issuance_guard(pid, ver, mbytes)
    except SystemExit as e:
        refuse(str(e))
    if mbytes != issued_m:
        refuse("rebuilt manifest differs from the committed issued manifest")
    say(0.85, "write")
    os.makedirs(a.out, exist_ok=True)
    tmp = os.path.join(a.out, f"{pid}-{ver}.zip.tmp")
    with open(tmp, "wb") as o:
        o.write(arch)
    os.replace(tmp, os.path.join(a.out, f"{pid}-{ver}.zip"))
    open(os.path.join(a.out, f"{pid}-{ver}.manifest.json"), "wb").write(issued_m)
    open(os.path.join(a.out, f"{pid}-{ver}.manifest.json.sig"), "wb").write(issued_sig)
    say(1.0, "done")
    print(f"PREPARED {pid}@{ver} manifest {hashlib.sha256(issued_m).hexdigest()} archive {hashlib.sha256(arch).hexdigest()} "
          f"{len(arch)} B", flush=True)


if __name__ == "__main__":
    main()
