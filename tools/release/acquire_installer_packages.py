#!/usr/bin/env python3
"""DEVELOPER TOOLING (PRV-R03): the product installs packages itself (Settings > Packages, or blueberry --provision);
this script is only the engineering route. Bootstrap: tools/release/requirements-engineering.txt (eng_preflight.py).

PH09-REL-INT02: owner-side acquisition of the optional engineering packages for an INSTALLED unified engineering
build (per-user installer, test trust). Not part of any bundle; the installer stays lightweight and core-only.

  GH_TOKEN=$(gh auth token) python tools/release/acquire_installer_packages.py --dest <folder>
  (PowerShell: $env:GH_TOKEN = gh auth token; python tools\\release\\acquire_installer_packages.py --dest <folder>)

One acquisition implementation: this wraps packaging/distribution/recovery/acquire_integrated_engineering.py (pins from
.github/workflows/product-i01-integrated.yml, bytes from the restricted Draft Releases through stage_from_release.py:
release record + canonical inventory + pins; a mismatch writes nothing). No Actions artifact, no embedded credential:
the token is the owner's own CLI login, passed through the environment to the GET-only recovery and never written.

What it adds for an installed build:
  * refuses a destination inside the installation folder (%LOCALAPPDATA%\\Programs\\Blueberry: an extra file there makes
    the version "damaged" for setup's verifier) or inside the user data root (%LOCALAPPDATA%\\Blueberry);
  * writes the Subtitle kit's TEST key (public key, fixed seed, test-trust builds only) next to the packages, and checks
    every acquired signature against the pinned engineering TEST public keys when the `cryptography` module is present;
  * writes start-blueberry-engineering.cmd, which points the Director and Subtitle "Install engineering packages"
    actions at this folder (BB_ENG_DIRECTOR_KIT, BB_ENG_SUBTITLE_KIT) and starts the installed launcher.
Media and ASR are imported in Packages from <dest>\\engineering\\media\\packages\\{runtime.ffmpeg-min,module.media} and
<dest>\\engineering\\asr\\module.asr. No transcription model is acquired (upstream weights, G11).
"""
import argparse, json, os, subprocess, sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import eng_preflight  # noqa: E402  (PRV-003: pinned dependencies, one friendly message instead of a traceback)
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
ACQ = os.path.join(ROOT, "packaging", "distribution", "recovery", "acquire_integrated_engineering.py")
DOMAIN = b"blueberry.package-manifest.v1\n"
# public engineering TEST keys (fixed seeds; accepted only by a test-trust package manager; never production trust)
TEST_KEYS = {
    "test-director-ci": "93f18842e485e68041a5f1bde914f98daf8396b5f305f7a9d8ce17109a037e00",
    "test-g-media-native": "e906b0e016e678e3f67e47215bf0f1abf47f3dcd8b4f64c74c7642127f25c9c2",
    "test-h-asr-native": "d87c98f88a745c3ac3a7a312bec420dac377fbce09be365a05263daec8e80563",
    "test-bb-subtitle-ci": "e22288d87e20a53cbba0c98db69193a2cd17aa6835a5fb95c374dbc131705751",
}
EXPECTED = {   # sub-folder -> package files acquired (the accepted identities; digests are checked by the recovery)
    "director": ["bb.director-0.8.2", "bb.materials.core-1.0.1", "bb.assets.interior-1.0.1"],
    "media/packages/runtime.ffmpeg-min": ["runtime.ffmpeg-min-8.1.4-bb.4"],
    "media/packages/module.media": ["module.media-1.1.1"],
    "asr/module.asr": ["module.asr-1.1.0"],
    "subtitle/packages": ["font.base-1.0.0", "bb.tpl.core-1.0.0", "bb.subtitle-1.1.0"],
}


def below(child, parent):
    c, p = os.path.normcase(os.path.realpath(child)), os.path.normcase(os.path.realpath(parent))
    return c == p or c.startswith(p.rstrip("\\/") + os.sep)


def per_user_roots():
    if os.name == "nt":
        lad = os.environ.get("LOCALAPPDATA", "")
        return [os.path.join(lad, "Programs", "Blueberry"), os.path.join(lad, "Blueberry")] if lad else []
    xdg = os.environ.get("XDG_DATA_HOME") or os.path.join(os.path.expanduser("~"), ".local", "share")
    return [os.path.join(xdg, "Programs", "Blueberry"), os.path.join(xdg, "blueberry")]


def verify_signatures(eng):
    try:
        from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PublicKey
    except ImportError:
        print("signature pre-check skipped (python 'cryptography' not installed); the package manager verifies on import")
        return True
    ok = True
    for sub, names in EXPECTED.items():
        for n in names:
            m = os.path.join(eng, sub, n + ".manifest.json")
            s = json.load(open(m + ".sig", encoding="utf-8"))
            try:
                Ed25519PublicKey.from_public_bytes(bytes.fromhex(TEST_KEYS[s["key_id"]])).verify(bytes.fromhex(s["sig"]), DOMAIN + open(m, "rb").read())
                print(f"  signature {n} {s['key_id']} OK")
            except Exception as x:
                ok = False
                print(f"  signature {n} {s.get('key_id')} FAIL ({type(x).__name__})")
    return ok


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--dest", required=True, help="a folder of your choice outside the installation and the user data root")
    ap.add_argument("--install-prefix", default="", help="the installation folder (default: the per-user default)")
    a = ap.parse_args()
    eng_preflight.require(need=("yaml",), want=("cryptography",), tool="acquire_installer_packages.py")
    dest = os.path.abspath(a.dest)
    fences = per_user_roots() + ([a.install_prefix] if a.install_prefix else [])
    for f in fences:
        if f and (below(dest, f) or below(f, dest)):
            sys.exit(f"refused: {dest} overlaps {f} (keep packages outside the installation and the user data root)")
    if not os.environ.get("GH_TOKEN"):
        sys.exit("set GH_TOKEN from your own GitHub CLI login (gh auth token); push access to the repository is required")
    os.makedirs(dest, exist_ok=True)
    r = subprocess.run([sys.executable, ACQ, "--into", dest])
    if r.returncode:
        sys.exit("acquisition failed; see above (nothing is installed)")
    eng = os.path.join(dest, "engineering")
    missing = [f"{sub}/{n}{ext}" for sub, ns in EXPECTED.items() for n in ns for ext in (".zip", ".manifest.json", ".manifest.json.sig")
               if not os.path.isfile(os.path.join(eng, sub, n + ext))]
    if missing:
        sys.exit(f"acquired layout incomplete: {missing}")
    with open(os.path.join(eng, "subtitle", "test_key.json"), "w", encoding="utf-8") as f:
        json.dump({"key_id": "test-bb-subtitle-ci", "public_key": TEST_KEYS["test-bb-subtitle-ci"], "allow": "native,data",
                   "note": "fixed public seed; test-* key; accepted only by bb_packages_testtrust"}, f, indent=1)
    if not verify_signatures(eng):
        sys.exit("a signature does not verify against the pinned engineering TEST keys; do not import")
    launcher = os.path.join(a.install_prefix or per_user_roots()[0], "blueberry-launcher.exe")
    with open(os.path.join(dest, "start-blueberry-engineering.cmd"), "w", encoding="utf-8", newline="\r\n") as f:
        f.write("@echo off\nrem Blueberry ENGINEERING-UNIFIED TEST-TRUST build: points the engineering package actions at this folder\n"
                f"set \"BB_ENG_DIRECTOR_KIT={os.path.join(eng, 'director')}\"\n"
                f"set \"BB_ENG_SUBTITLE_KIT={os.path.join(eng, 'subtitle')}\"\n"
                f"start \"\" \"{launcher}\"\n")
    print(f"ACQUIRED: 9 packages under {eng} (verified; keep local, never upload or commit).\n"
          f"Start Blueberry with {os.path.join(dest, 'start-blueberry-engineering.cmd')}, then:\n"
          "  Director Studio -> Install engineering packages; Subtitle Studio -> Install engineering packages;\n"
          f"  Packages -> import {os.path.join(eng, 'media', 'packages', 'runtime.ffmpeg-min')}, then module.media, then {os.path.join(eng, 'asr', 'module.asr')}")


if __name__ == "__main__":
    main()
