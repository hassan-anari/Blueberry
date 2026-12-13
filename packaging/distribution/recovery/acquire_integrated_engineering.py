#!/usr/bin/env python3
"""BB-PRODUCT-INT04: owner-side acquisition of the exact restricted packages the integrated engineering build uses.

Thin wrapper only: the pins are read from .github/workflows/product-i01-integrated.yml (the same values the gate verified)
and the bytes are recovered by the ONE acquisition implementation, recovery/director/stage_from_release.py (Draft Releases,
release record + canonical inventory + pins). Nothing is rebuilt, reissued or substituted.

  GH_TOKEN=$(gh auth token) python packaging/distribution/recovery/acquire_integrated_engineering.py --into <unzipped build>

Layout written under <build>/engineering (keep it local; never upload, cache or commit it):
  director/            bb.director 0.8.2 + packs 1.0.1 + combined index  -> Director Studio "Install engineering packages"
  subtitle/packages/   bb.subtitle 1.1.0, bb.tpl.core 1.0.0, font.base 1.0.0 -> Subtitle Studio "Install engineering packages"
                       (test_key.json and samples ship with the build)
  media/packages/...   runtime.ffmpeg-min 8.1.4-bb.4, module.media 1.1.1   -> Packages: import each manifest (bbf_pkg_import)
  asr/module.asr/      module.asr 1.1.0                                    -> Packages: import
A transcription model package is NOT included (upstream weights, G11; build it with engines/asr/packaging/make_packages.py).
"""
import argparse, os, shutil, subprocess, sys, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "tools", "release"))
import eng_preflight  # noqa: E402  (PRV-003: friendly preflight before the first third-party import)
eng_preflight.require(need=("yaml",), want=(), tool="acquire_integrated_engineering.py")
import yaml  # noqa: E402


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--into", required=True, help="the unzipped integrated engineering build folder")
    ap.add_argument("--workflow", default=os.path.join(ROOT, ".github", "workflows", "product-i01-integrated.yml"))
    a = ap.parse_args()
    if not os.environ.get("GH_TOKEN"):
        sys.exit("set GH_TOKEN from your own GitHub CLI login (gh auth token); push access to the repository is required")
    env = yaml.safe_load(open(a.workflow, encoding="utf-8"))["env"]
    e = dict(os.environ, CANON_SUMS=env["DIR_CANON_SUMS"], PACK_CANONICAL_SUMS=env["DIR_PACK_SUMS"],
             SUBTITLE_SUMS=env["SUBTITLE_SUMS"], MEDIA_SUMS=env["MEDIA_SUMS"], ASR_SUMS=env["ASR_SUMS"])
    eng = os.path.join(os.path.abspath(a.into), "engineering")
    with tempfile.TemporaryDirectory() as t:
        r = subprocess.run([sys.executable, os.path.join(HERE, "director", "stage_from_release.py"), "--root", t,
                            "--parts", "canon,subtitle,media"], env=e)
        if r.returncode:
            sys.exit("recovery failed; nothing written")
        for src, dst in (("canon", "director"), ("subtitle/packages", "subtitle/packages"), ("media", "media"), ("asr", "asr")):
            d = os.path.join(eng, dst)
            os.makedirs(os.path.dirname(d), exist_ok=True)
            shutil.copytree(os.path.join(t, src), d, dirs_exist_ok=True)
    print(f"engineering packages staged under {eng} (verified; keep local)")


if __name__ == "__main__":
    main()
