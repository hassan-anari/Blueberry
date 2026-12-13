#!/usr/bin/env python3
"""PH06-SEM-ACT01: LOCAL construction of the Semantic FP32 model package on the user's own machine (Personal V1).

    build_local_model_package.py --work DIR --out DIR [--trust test] [--skip-download]

Why local: the FP32 ONNX is a conversion of the pinned upstream PyTorch snapshot (unchanged PR #8 reference.py); model
weight redistribution is NOT authorised (#105 C1, G11), so no ONNX or weights may ever be uploaded to GitHub, a CI
artifact, a cache or a release. The user runs this tool explicitly; nothing in Blueberry downloads on launch.

Steps (each one refuses on any mismatch, nothing is ever substituted):
  1. download the pinned upstream files (repo Reza2kn/ShenavaSanj-v1.0 at revision c1f2c771..., model/PIN.txt) into
     --work (resumable; skipped when present and digest-correct), verify every SHA-256 against model/PIN.txt
  2. check the pinned conversion toolchain (torch 2.15.0+cpu, transformers 5.26.0, tokenizers 0.23.3, onnx 1.23.2,
     onnxruntime 1.32.0) -- the user installs it; this tool never installs anything
  3. convert with the unchanged engines/semantic/model/reference.py --export
  4. the FP32 ONNX must equal the frozen content pin 189cd1a5... and vocab.txt its pin 8d960672...
  5. emit bb.semantic.shenavasanj-fp32 1.0.0-bb.1 (kind semantic-model, class model) flat into --out for the in-app
     "Install from folder" (bbsem_install). Signing: --trust test = the engineering TEST key test-j-semantic-model
     (public seed; accepted only by test-trust builds). The personal-use local model trust path is the owner
     decision E1/E2-L (SEMANTIC_TRUST_CEREMONY_PROPOSAL.md) and is NOT implemented here.
The --out folder is refused inside a git work tree, so the weights cannot be committed by accident.
"""
import argparse, hashlib, importlib, os, shutil, subprocess, sys, urllib.request

HERE = os.path.dirname(os.path.abspath(__file__))
SEM = os.path.abspath(os.path.join(HERE, ".."))
sys.path.insert(0, HERE)
import make_packages as mp  # noqa: E402

PIN_FP32 = "189cd1a588b9c7c18bb564a51638d0a5c65646d6d3aa4342a75e3eee89e3f6c2"
PIN_VOCAB = "8d960672ac78c1c4c7adcf44dcfe0a4a4073f24ae575fd4ad6b8c7c8d5493a3c"
PKG_ID, PKG_VER = "bb.semantic.shenavasanj-fp32", "1.0.0-bb.1"
TOOLCHAIN = {"torch": "2.15.0", "transformers": "5.26.0", "tokenizers": "0.23.3", "onnx": "1.23.2", "onnxruntime": "1.32.0"}


def fsha(p):
    h = hashlib.sha256()
    with open(p, "rb") as f:
        for b in iter(lambda: f.read(1 << 20), b""):
            h.update(b)
    return h.hexdigest()


def pins():
    out = {}
    for line in open(os.path.join(SEM, "model", "PIN.txt"), encoding="utf-8"):
        p = line.split()
        if p and p[0] == "repo": out["repo"] = p[1]
        if p and p[0] == "revision": out["revision"] = p[1]
        if p and p[0] == "sha256": out.setdefault("files", {})[p[1]] = (p[2], int(p[3]))
    return out


def in_git_tree(path):
    d = os.path.abspath(path)
    while True:
        if os.path.exists(os.path.join(d, ".git")):
            return d
        nd = os.path.dirname(d)
        if nd == d:
            return None
        d = nd


def download(url, dst, want_sha, want_bytes):
    if os.path.exists(dst) and os.path.getsize(dst) == want_bytes and fsha(dst) == want_sha:
        print(f"  present  {os.path.basename(dst)}"); return
    part = dst + ".part"
    have = os.path.getsize(part) if os.path.exists(part) else 0
    req = urllib.request.Request(url, headers={"Range": f"bytes={have}-"} if have else {})
    with urllib.request.urlopen(req, timeout=60) as r, open(part, "ab" if have and r.status == 206 else "wb") as f:
        shutil.copyfileobj(r, f, 1 << 20)
    if os.path.getsize(part) != want_bytes or fsha(part) != want_sha:
        os.remove(part)
        raise SystemExit(f"REFUSED: {os.path.basename(dst)} does not match model/PIN.txt (deleted)")
    os.replace(part, dst)
    print(f"  verified {os.path.basename(dst)} {want_sha[:12]}")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--work", required=True); ap.add_argument("--out", required=True)
    ap.add_argument("--trust", choices=["test"], default="test"); ap.add_argument("--skip-download", action="store_true")
    # PH06-SEM-ACT03 (L2 preparation): byte-reproducible package (ZIP_STORED, fixed order/timestamps) under a NEW version;
    # the default build (1.0.0-bb.1, DEFLATE) is unchanged. Production signing of such a manifest is an owner step (E1/E2).
    ap.add_argument("--deterministic", action="store_true")
    ap.add_argument("--version", help="package version with --deterministic (must differ from " + PKG_VER + ")")
    a = ap.parse_args()
    if a.deterministic and (not a.version or a.version == PKG_VER):
        raise SystemExit(f"REFUSED: --deterministic needs --version other than {PKG_VER} (immutable versions: different bytes, new version)")
    ver = a.version if a.deterministic else PKG_VER
    for d in (a.work, a.out):
        g = in_git_tree(d)
        if g:
            raise SystemExit(f"REFUSED: {d} is inside the git work tree {g}; model weights must never be committed")
    p = pins(); hf = os.path.join(a.work, "hf"); os.makedirs(hf, exist_ok=True)
    print(f"1. upstream snapshot {p['repo']} @ {p['revision']}")
    for name, (sha, n) in sorted(p["files"].items()):
        dst = os.path.join(hf, name)
        if a.skip_download:
            if not (os.path.exists(dst) and fsha(dst) == sha):
                raise SystemExit(f"REFUSED: {name} missing or not the pinned bytes")
            continue
        download(f"https://huggingface.co/{p['repo']}/resolve/{p['revision']}/{name}", dst, sha, n)
    lic = os.path.join(hf, "LICENSE")
    if not os.path.exists(lic) and not a.skip_download:
        urllib.request.urlretrieve(f"https://huggingface.co/{p['repo']}/resolve/{p['revision']}/LICENSE", lic)
    if a.deterministic:   # L2: every packaged byte must be pinned, the upstream LICENSE included (owner records it in PIN.txt)
        if "LICENSE" not in p.get("files", {}):
            raise SystemExit("REFUSED: --deterministic needs the upstream LICENSE pinned in engines/semantic/model/PIN.txt "
                             "(\"sha256 LICENSE <sha256> <bytes>\", an owner step); nothing emitted")
        if not os.path.exists(lic) or fsha(lic) != p["files"]["LICENSE"][0]:
            raise SystemExit("REFUSED: LICENSE is not its pin; nothing emitted")
    print("2. conversion toolchain")
    for mod, ver in TOOLCHAIN.items():
        try:
            got = importlib.import_module(mod).__version__.split("+")[0]
        except Exception:
            raise SystemExit(f"REFUSED: {mod}=={ver} is not installed (install the pinned toolchain yourself; see SEMANTIC_ACQUISITION.md)")
        if got != ver:
            raise SystemExit(f"REFUSED: {mod} {got} is not the pinned {ver}")
    print("3. conversion (unchanged reference.py --export)")
    onnx_dir = os.path.join(a.work, "onnx"); os.makedirs(onnx_dir, exist_ok=True)
    subprocess.run([sys.executable, os.path.join(SEM, "model", "reference.py"), hf, os.path.join(SEM, "eval", "semantic_eval_fa.jsonl"), onnx_dir, "--export"],
                   check=True, env=dict(os.environ, REF_THREADS=os.environ.get("REF_THREADS", "4")))
    onnx = os.path.join(onnx_dir, "shenavasanj_fp32.onnx"); vocab = os.path.join(hf, "vocab.txt")
    print("4. content pins")
    got = fsha(onnx)
    if got != PIN_FP32:
        raise SystemExit(f"REFUSED: converted FP32 ONNX {got} is not the frozen content pin {PIN_FP32} (nothing emitted)")
    if fsha(vocab) != PIN_VOCAB:
        raise SystemExit("REFUSED: vocab.txt is not its pin")
    print(f"   FP32 ONNX = {PIN_FP32}")
    print(f"5. package {PKG_ID} {ver} (signing: {a.trust} key {mp.KEY_ID}, engineering only{', deterministic L2 archive' if a.deterministic else ''})")
    stage = os.path.join(a.work, "pkg-stage"); shutil.rmtree(stage, ignore_errors=True); os.makedirs(os.path.join(stage, "m"))
    shutil.copy(onnx, os.path.join(stage, "m", "shenavasanj_fp32.onnx")); shutil.copy(vocab, os.path.join(stage, "m", "vocab.txt"))
    sys.argv = ["make_packages.py", "model", "--onnx-dir", os.path.join(stage, "m"), "--license", lic, "--out", os.path.join(stage, "dist"),
                "--variant", "fp32", "--version", ver, "--source-sha", "local-build", "--run-url", "local (user machine)"] + (["--deterministic"] if a.deterministic else [])
    mp.main()
    os.makedirs(a.out, exist_ok=True)
    src = os.path.join(stage, "dist", "packages", PKG_ID)
    for n in sorted(os.listdir(src)):
        shutil.copy(os.path.join(src, n), os.path.join(a.out, n))
    shutil.rmtree(stage, ignore_errors=True)
    z = os.path.join(a.out, f"{PKG_ID}-{ver}.zip")
    print(f"DONE: {a.out} holds {PKG_ID} {ver} ({os.path.getsize(z)} B archive). Copy runtime.semantic-ort-1.32.0-bb.2.* beside it "
          "and choose this folder in Subtitle Studio > Optional > Install. Never upload this folder anywhere.")


if __name__ == "__main__":
    main()
