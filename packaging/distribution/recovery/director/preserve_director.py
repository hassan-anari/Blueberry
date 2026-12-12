#!/usr/bin/env python3
"""PH09-PKG-I02 (T-3): interim preservation of the accepted Director package identities, following the DUR-1/DUR-5
pattern of integrations/media_asr/recovery: download each source artifact BY ID, verify its zip SHA-256 and every
accepted package file inside it, and stage the zips UNCHANGED as one bundle for actions/upload-artifact.

Only sources that are within --within-days of expiry are preserved (no unnecessary renewal); --all preserves every
source (use for a scheduled renewal 14 days before the earliest expiry). Nothing is rebuilt, re-signed or reissued.
The produced bundle is recovered with integrations/media_asr/recovery/recover_from_bundle.py --pin
packaging/distribution/recovery/director/bundle.json (same format, same fail-closed checks).

  GH_TOKEN=... python3 preserve_director.py preserve --out bundle [--within-days 30 | --all] [--repo owner/name]
  python3 preserve_director.py verify-zip SOURCE_ID FILE.zip         # offline check of one source zip
"""
import argparse, datetime, hashlib, io, json, os, sys, urllib.error, urllib.request, zipfile

# Accepted identities, copied from .github/workflows/phase05-director-studio.yml (CANON_SUMS, RT_SUMS, FAKE_SUMS,
# PACK_CANONICAL_SUMS, HIST_081_SUMS) and verified against the artifacts on 2026-12-12 (PH09-PKG-I01).
CANON = {"bb.director-0.8.2.zip": "e2aec9903598e11a9b5a60f22cd11fb32e9c0b4bf63c73b4d54184d4fc4a9485",
         "bb.director-0.8.2.manifest.json": "53c2c2ddf5b15fec7ce1221537f952c61fe244904bcc84fd301e4af4ca9c30db",
         "bb.director-0.8.2.manifest.json.sig": "60ae59979b3285fda9e2a3de25bf93865344402c0fc0307e3fab36d5763fe670"}
PACKS = {"bb.assets.interior-1.0.1.zip": "37ef1d9c0dfdf04ff25a0de96f523f3b9dba14e864dc00550f2cc40a7473f12c",
         "bb.assets.interior-1.0.1.manifest.json": "10c10a91168b69f717a17d77482f922af2b1b1112e116c1f791005ad4fb7640a",
         "bb.assets.interior-1.0.1.manifest.json.sig": "ba0cf722554c133dcc1599e20568243800423091a439c1a0f724aef1b9025693",
         "bb.materials.core-1.0.1.zip": "8f97d808b2f63b9c68c9900f95ec55cd9fa855cc238b8889badfa7a9a5543e4f",
         "bb.materials.core-1.0.1.manifest.json": "796add12ca0a6136a53bc60af8a36d5a20a8df3bc172151f3c135ba33b5ba0fa",
         "bb.materials.core-1.0.1.manifest.json.sig": "fb9d6d55229390251f374c9dcd086104114b9049f1039e962e183bf1da1d0ca7"}
RT = {"bb.director.gpu.r3d-0.7.0.zip": "12d4c0a49ff901261af81dd147184a7d7acba899aedb1c57682bf24b51a6e10b",
      "bb.director.gpu.r3d-0.7.0.manifest.json": "f6de234c45c902b5e53f589a6cb65fdbafe2d39c38b3c6069f10503671af82db",
      "bb.director.gpu.r3d-0.7.0.manifest.json.sig": "7902e4b8e04aca0c6c73015a00bc1192b1613cbae9712e007204e0fe225b44f8"}
FAKE = {"bb.director.gpu.r3d-0.7.0.zip": "d1afecf7690d61d0083810bed1cf1ecc3733543a7453a903c6043769d770b210",
        "bb.director.gpu.r3d-0.7.0.manifest.json": "ad143b99cc3e72853aa5d9c820aa39580a20d3ae87e75c6798d958d22bc54780"}
HIST081 = {"bb.director-0.8.1.zip": "0554be4d5e70803d5c246f1a5ecf12be47fd984870c9161649a89c7772ce2d28",
           "bb.director-0.8.1.manifest.json": "e96dc1e2c55f0b652fc0cfdde276fe76627ce446958611aa84b1d5fc638367ba",
           "bb.director-0.8.1.manifest.json.sig": "7b4a9df5718ae1ccea7480a5fed9a96adf7b8ed319663df72493338343e79a73"}


def pre(prefix, d):
    return {prefix + k: v for k, v in d.items()}


SOURCES = [
    {"id": "16514246940", "name": "director-combined-packages-0.8.2", "run": "48769611455",
     "sha256": "e807e0a0c3956385167a7ed5f7d5d2d25fe7684d7ac562500e1b7c4880660766",
     "role": "bb.director 0.8.2 (designated producing run, CANON_RUN_ID) + packs 1.0.1", "members": {**CANON, **PACKS}},
    {"id": "16514311812", "name": "director-combined-kit", "run": "48769611455",
     "sha256": "e2229682b11843ab56effa66e3c2b58c12afcc61e83ce0b72d660dd19494e614",
     "role": "engineering kit: bb.director 0.8.2 + packs 1.0.1 + GPU runtime 0.7.0 (T-1 runtime source)",
     "members": {**CANON, **PACKS, **RT}},
    {"id": "16429669848", "name": "director-gpu-packages", "run": "48598081727",
     "sha256": "b10bb81f0bb342d167515fe0c89d4755023d1f414aaca0824a899f14da660456",
     "role": "historical RT_RUN_ID artifact: GPU runtime 0.7.0 + 0.7.1-test.1 refusal identity + fake test doubles",
     "members": {**pre("gpu/", RT), **pre("fake/", FAKE), **pre("cpu/", PACKS)}},
    {"id": "16456518930", "name": "director-combined-packages-0.8.1", "run": "48646656304",
     "sha256": "e33b8f22df9e56ad54f5933e9b8c950c8fe3f84b3753ab2944e0bc03425977c9",
     "role": "historical bb.director 0.8.1 refusal control (HIST_081_RUN_ID) + packs 1.0.1", "members": {**HIST081, **PACKS}},
]
WEIGHT_EXT = (".onnx", ".safetensors", ".bin", ".pt", ".gguf", ".tzf", ".ort")


def sha(b):
    return hashlib.sha256(b).hexdigest()


class _NoRedirect(urllib.request.HTTPRedirectHandler):
    def redirect_request(self, *a, **k):
        return None


def api(repo, path, token):
    req = urllib.request.Request(f"https://api.github.com/repos/{repo}{path}",
                                 headers={"Authorization": f"Bearer {token}", "Accept": "application/vnd.github+json"})
    with urllib.request.urlopen(req) as r:
        return json.loads(r.read())


def download(repo, aid, token):
    req = urllib.request.Request(f"https://api.github.com/repos/{repo}/actions/artifacts/{aid}/zip",
                                 headers={"Authorization": f"Bearer {token}", "Accept": "application/vnd.github+json"})
    try:
        urllib.request.build_opener(_NoRedirect).open(req)
        raise SystemExit("expected a redirect to the artifact blob")
    except urllib.error.HTTPError as e:
        if e.code != 302:
            raise SystemExit(f"artifact {aid}: HTTP {e.code} (expired or inaccessible)")
        loc = e.headers["Location"]
    with urllib.request.urlopen(loc) as r:  # pre-signed blob URL, no Authorization header
        return r.read()


def verify_members(src, data):
    z = zipfile.ZipFile(io.BytesIO(data))
    names = set(z.namelist())
    bad = [n for n in names if n.lower().endswith(WEIGHT_EXT)]
    if bad:
        return [f"weight-like file present: {bad}"]
    errs = []
    for m, want in src["members"].items():
        if m not in names:
            errs.append(f"missing {m}")
        elif sha(z.read(m)) != want:
            errs.append(f"{m} sha256 {sha(z.read(m))} != {want}")
    return errs


def cmd_preserve(a):
    token = os.environ["GH_TOKEN"]
    now = datetime.datetime.now(datetime.timezone.utc)
    os.makedirs(a.out, exist_ok=True)
    sel, log, fail = [], [], 0
    for s in SOURCES:
        meta = api(a.repo, f"/actions/artifacts/{s['id']}", token)
        exp = datetime.datetime.fromisoformat(meta["expires_at"].replace("Z", "+00:00"))
        left = (exp - now).total_seconds() / 86400
        if meta.get("expired"):
            log.append(f"FAIL {s['id']} {s['name']}: EXPIRED {meta['expires_at']}")
            fail = 1
            continue
        if meta["name"] != s["name"] or meta.get("digest", "").removeprefix("sha256:") not in ("", s["sha256"]):
            log.append(f"FAIL {s['id']}: API name/digest {meta['name']} {meta.get('digest')} != {s['name']} {s['sha256']}")
            fail = 1
            continue
        if not (a.all or left <= a.within_days):
            log.append(f"SKIP {s['id']} {s['name']}: {left:.1f} days of retention left (> {a.within_days}); not renewed")
            continue
        data = download(a.repo, s["id"], token)
        errs = ([f"zip sha256 {sha(data)} != {s['sha256']}"] if sha(data) != s["sha256"] else []) or verify_members(s, data)
        if errs:
            log.append(f"FAIL {s['id']} {s['name']}: " + "; ".join(errs))
            fail = 1
            continue
        fn = f"{s['id']}_{s['name']}.zip"
        open(os.path.join(a.out, fn), "wb").write(data)
        sel.append(s)
        log.append(f"OK   {s['id']} {s['name']} sha256={s['sha256']} members={len(s['members'])} days_left={left:.1f} -> preserved")
    print("\n".join(log))
    if fail:
        sys.exit(1)
    open(os.path.join(a.out, "SELECTION.txt"), "w").write("\n".join(log) + "\n")
    if not sel:
        print("nothing within the renewal window: no bundle staged")
        open(os.path.join(a.out, "EMPTY"), "w").write("")
        return
    with open(os.path.join(a.out, "EXPECTED.txt"), "w") as fh:
        for s in sel:
            fh.write(f"{s['id']} {s['sha256']} {s['name']} run{s['run']}\n")
    with open(os.path.join(a.out, "SHA256SUMS.txt"), "w") as fh:
        for s in sel:
            fh.write(f"{s['sha256']}  {s['id']}_{s['name']}.zip\n")
    with open(os.path.join(a.out, "MEMBERS.json"), "w") as fh:
        json.dump({s["id"]: {"name": s["name"], "role": s["role"], "members": s["members"]} for s in sel}, fh, indent=1)
    open(os.path.join(a.out, "README.txt"), "w").write(
        "PH09-PKG-I02 Director interim preservation bundle (T-3). ENGINEERING / TEST-signed packages only; NOT a release;\n"
        "no model weights; zips are byte-identical copies of the listed Actions artifacts (downloaded by id, digest-verified).\n"
        "Internal preservation only; do not redistribute (signing #80 R-1, licence G11).\n"
        f"source_sha={os.environ.get('GITHUB_SHA', 'local')} run={os.environ.get('GITHUB_RUN_ID', 'local')}\n")


def cmd_verify_zip(a):
    s = [x for x in SOURCES if x["id"] == a.source_id]
    if not s:
        sys.exit(f"unknown source {a.source_id}")
    data = open(a.zip, "rb").read()
    errs = ([f"zip sha256 {sha(data)} != {s[0]['sha256']}"] if sha(data) != s[0]["sha256"] else []) or verify_members(s[0], data)
    print(f"{a.source_id} {s[0]['name']}: " + ("OK" if not errs else "FAIL " + "; ".join(errs)))
    sys.exit(1 if errs else 0)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sp = ap.add_subparsers(dest="cmd", required=True)
    p = sp.add_parser("preserve")
    p.add_argument("--out", required=True)
    p.add_argument("--within-days", type=float, default=30)
    p.add_argument("--all", action="store_true")
    p.add_argument("--repo", default=os.environ.get("GITHUB_REPOSITORY", "hassan-anari/Blueberry"))
    v = sp.add_parser("verify-zip")
    v.add_argument("source_id")
    v.add_argument("zip")
    a = ap.parse_args()
    (cmd_preserve if a.cmd == "preserve" else cmd_verify_zip)(a)


if __name__ == "__main__":
    main()
