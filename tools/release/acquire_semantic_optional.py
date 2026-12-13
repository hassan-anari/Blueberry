#!/usr/bin/env python3
"""BB-PRODUCT-INT06: owner-side acquisition of the OPTIONAL Semantic FP32 engineering set for an installed unified
engineering build (TEST trust). Never part of the installer bundle (core-only); nothing is downloaded by Blueberry itself.

  GH_TOKEN=$(gh auth token) python tools/release/acquire_semantic_optional.py --dest D:\\blueberry-semantic
  (PowerShell: $env:GH_TOKEN = gh auth token; python tools\\release\\acquire_semantic_optional.py --dest D:\\blueberry-semantic)

What it writes into --dest (flat, exactly the layout the Studio's Optional card "Install from folder" reads):
  bb.subtitle-1.2.0-eng.1.{zip,manifest.json,manifest.json.sig}            FP32 engineering engine (restricted draft
                                                                           pkg/bb.subtitle/v1.2.0-eng.1, release 480009153)
  runtime.semantic-ort-1.32.0-bb.2.{zip,manifest.json,manifest.json.sig}   accepted engineering runtime (draft 479658993)
Bytes come only from the restricted Draft Releases through packaging/distribution/release_store.py recover (release
record + canonical inventory digests; a mismatch writes nothing further). No Actions artifact, no embedded credential.

The MODEL is never acquired here (weights are not redistributable and never stored in GitHub, CI, caches or releases).
Construct it locally afterwards, into the same folder:
  python engines/semantic/packaging/build_local_model_package.py --work <work-dir outside git> --out <dest>
which writes bb.semantic.shenavasanj-fp32 1.0.0-bb.1 (content pins ONNX 189cd1a5.../vocab 8d960672..., TEST key
test-j-semantic-model). Then in Blueberry: Subtitle Studio > Optional > enter the folder > Check folder > Install.

Refuses a destination inside a git work tree, the installation folder or the user data root.
"""
import argparse, hashlib, json, os, subprocess, sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
STORE = os.path.join(ROOT, "packaging", "distribution", "release_store.py")
RELEASES = os.path.join(ROOT, "packaging", "distribution", "releases.v1.json")
UI = os.path.join(ROOT, "src", "ui", "bb_semantic_opt.c")
PACKAGES = ["bb.subtitle@1.2.0-eng.1", "runtime.semantic-ort@1.32.0-bb.2"]
TEST_KEYS = {"bb.subtitle": ("test-bb-subtitle-ci", "e22288d87e20a53cbba0c98db69193a2cd17aa6835a5fb95c374dbc131705751"),
             "runtime.semantic-ort": ("test-j-semantic-runtime", "7b9eb51f1a40781728ccb5e606bec1b11b4af0dba7acaf25e13ac2a70142a5c2")}
PRODUCT_PINS = {"bb.subtitle@1.2.0-eng.1": "BBSEM_ENG_ENGINE_MANIFEST_SHA256",
                "runtime.semantic-ort@1.32.0-bb.2": "83129ba3db8b24d248f6c3e23fd237bcd72dd2e66608c139624b891e1fec630d"}


def below(child, parent):
    c, p = os.path.normcase(os.path.realpath(child)), os.path.normcase(os.path.realpath(parent))
    return c == p or c.startswith(p.rstrip("\\/") + os.sep)


def refused_roots():
    if os.name == "nt":
        lad = os.environ.get("LOCALAPPDATA", "")
        return [os.path.join(lad, "Programs", "Blueberry"), os.path.join(lad, "Blueberry")] if lad else []
    xdg = os.environ.get("XDG_DATA_HOME") or os.path.join(os.path.expanduser("~"), ".local", "share")
    return [os.path.join(xdg, "Programs", "Blueberry"), os.path.join(xdg, "blueberry")]


def in_git(path):
    p = os.path.realpath(path)
    while True:
        if os.path.exists(os.path.join(p, ".git")):
            return True
        q = os.path.dirname(p)
        if q == p:
            return False
        p = q


def sha_file(p):
    with open(p, "rb") as f:
        return hashlib.sha256(f.read()).hexdigest()


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--dest", required=True)
    a = ap.parse_args()
    dest = os.path.abspath(a.dest)
    for r in refused_roots():
        if below(dest, r):
            sys.exit(f"REFUSED: {dest} is inside {r} (installation or user data); choose a separate folder")
    if in_git(dest):
        sys.exit(f"REFUSED: {dest} is inside a git work tree (the locally built model must never be committed)")
    if not os.environ.get("GH_TOKEN"):
        sys.exit("REFUSED: GH_TOKEN is not set (restricted drafts need the owner's own token with push access: gh auth token)")
    ui = open(UI, encoding="utf-8").read()
    rel = json.load(open(RELEASES, encoding="utf-8"))["releases"]
    os.makedirs(dest, exist_ok=True)
    for pkg in PACKAGES:
        r = subprocess.run([sys.executable, STORE, "recover", "--package", pkg, "--dest", dest, "--files-only"])
        if r.returncode:
            sys.exit(f"FAIL: {pkg} not recovered (nothing else acquired)")
        pid, ver = pkg.split("@")
        man = os.path.join(dest, f"{pid}-{ver}.manifest.json")
        pin = PRODUCT_PINS[pkg]
        if not all(c in "0123456789abcdef" for c in pin):
            import re
            pin = re.search(r'#define %s "([0-9a-f]{64})"' % pin, ui).group(1)
        got = sha_file(man)
        if got != pin or got != rel[pkg]["assets"][f"{pid}-{ver}.manifest.json"]["sha256"]:
            sys.exit(f"FAIL: {pkg} manifest {got} is not the product pin {pin}")
        print(f"PIN OK {pkg}: manifest {got} = product install pin = release record")
        try:
            from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PublicKey
            s = json.load(open(man + ".sig", encoding="utf-8"))
            kid, pub = TEST_KEYS[pid]
            assert s["key_id"] == kid, s["key_id"]
            Ed25519PublicKey.from_public_bytes(bytes.fromhex(pub)).verify(bytes.fromhex(s["sig"]), b"blueberry.package-manifest.v1\n" + open(man, "rb").read())
            print(f"SIGNATURE OK {pkg}: engineering TEST key {kid} (not production trust)")
        except ImportError:
            print(f"(signature not checked here: pip install cryptography; the package manager verifies it on install)")
    print()
    print(f"ACQUIRED into {dest}: bb.subtitle 1.2.0-eng.1 (FP32 engineering engine) + runtime.semantic-ort 1.32.0-bb.2.")
    print("NEXT (owner, local machine): construct the model into the same folder, then install from the Studio:")
    print(f"  python engines/semantic/packaging/build_local_model_package.py --work <work-dir outside git> --out \"{dest}\"")
    print("  Blueberry > Subtitle Studio > Optional > folder = this folder > Check folder > Install (user-initiated; one Job Center job)")


if __name__ == "__main__":
    main()
