#!/usr/bin/env python3
"""PH09-PKG-I03: recover the restricted Director packages from the same-repository Draft Releases INSIDE the job that
consumes them, and stage the layouts the Director workflow uses. Nothing is handed to another job: no Actions
artifact, cache or log ever receives package bytes (the boundary fixed by PH09-PKG-I03).

  GH_TOKEN=<push-capable token> python stage_from_release.py --root DIR --parts canon,rt,kit,hist081 [--canon-dir D]

Parts (each byte-verified against the release record, the canonical inventory AND the workflow's pinned sums):
  canon    DIR/canon        bb.director 0.8.2 + packs 1.0.1 + combined index (packages.json, SHA256SUMS.txt)
                            CANON_SUMS, PACK_CANONICAL_SUMS and the index's own SHA256SUMS.txt
  rt       DIR/rtsrc/{gpu,fake} as recovered (RT_SUMS / FAKE_SUMS) and DIR/tk/{rt,fake} staged as the engine job does
  kit      DIR/kit          canon (or --canon-dir) + runtime 0.7.0 row (engineering kit; never uploaded)
  hist081  DIR/hist081      historical 0.8.1 control (HIST_081_SUMS)
  packs    DIR/packs        accepted packs 1.0.1 only (PACK_CANONICAL_SUMS); --packs-into D (repeatable) copies them into
                            a locally built directory whose artifact was uploaded WITHOUT them (test kit, produced canon)
  subtitle DIR/subtitle/packages  bb.subtitle 1.1.0 + bb.tpl.core 1.0.0 + font.base 1.0.0 (SUBTITLE_SUMS = the accepted
                            run's own import/ sums of artifact 16424446582; BB-PRODUCT-INT04, consumers phase06-subtitle-studio,
                            phase06-ma-i01 MA-06, product-i01-integrated)
  media    DIR/media/packages/{runtime.ffmpeg-min,module.media} and DIR/asr/module.asr: the ISSUED runtime.ffmpeg-min
                            8.1.4-bb.4 + module.media 1.1.1 and module.asr 1.1.0, in the exact layout of inner artifacts
                            16423014801 / 16425675775 (MEDIA_SUMS / ASR_SUMS = those artifacts' own SHA256SUMS lines;
                            BB-PRODUCT-INT04, consumers phase06-ma-i01, product-i01-integrated)

Run it from a TRUSTED checkout of this repository (the workflow's own commit), never from the code under test, and pass
the token only to this step. Prints file names and digests only, never a download URL or a token.
"""
import argparse, hashlib, json, os, shutil, sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.abspath(os.path.join(HERE, "..", "..")))
import release_store as rs  # noqa: E402


def sha(b):
    return hashlib.sha256(b).hexdigest()


def sums_env(key, required=True):
    v = os.environ.get(key, "")
    if not v and required:
        raise SystemExit(f"{key} is not set")
    return [tuple(e.split(" ", 1)) for e in v.split(";") if e.strip()]


def recover(key, dest, unflatten=False):
    store = json.load(open(rs.RELEASES, encoding="utf-8"))["releases"]
    inv = {f"{e['id']}@{e['version']}": e for e in json.load(open(rs.INVENTORY, encoding="utf-8"))["packages"]}
    rec = store[key]
    want = {f["name"]: f["sha256"] for f in inv[key]["files"]} if key in inv else {}
    for name, v in sorted(rec["assets"].items()):
        if name in ("PROVENANCE.json", "SHA256SUMS.txt"):
            continue
        st, b = rs.asset_bytes(v["asset_id"])
        if st != 200:
            raise SystemExit(f"{key}/{name}: HTTP {st} (draft assets need a token with push access)")
        if sha(b) != v["sha256"] or (name in want and sha(b) != want[name]):
            raise SystemExit(f"FAIL {key}/{name}: digest mismatch, nothing written")
        out = os.path.join(dest, name.replace("__", "/") if unflatten else name)
        os.makedirs(os.path.dirname(out), exist_ok=True)
        open(out, "wb").write(b)
        print(f"  {key} {name} {sha(b)}")
    if set(want) - set(rec["assets"]):
        raise SystemExit(f"FAIL {key}: release lacks {sorted(set(want) - set(rec['assets']))}")


def check(d, pairs, label):
    for h, n in pairs:
        got = sha(open(os.path.join(d, n), "rb").read())
        if got != h:
            raise SystemExit(f"FAIL {label}: {n} {got} != {h}")
    print(f"{label}: {len(pairs)}/{len(pairs)} OK")


def check_sumsfile(d):
    pairs = []
    for line in open(os.path.join(d, "SHA256SUMS.txt"), encoding="utf-8"):
        if line.strip():
            h, n = line.split(None, 1)
            pairs.append((h, n.strip().lstrip("*").removeprefix("./")))
    check(d, pairs, f"{os.path.basename(d)}/SHA256SUMS.txt")


def write_sums(d, exclude_self=True):
    names = sorted(n for n in os.listdir(d) if os.path.isfile(os.path.join(d, n)) and not (exclude_self and n == "SHA256SUMS.txt"))
    open(os.path.join(d, "SHA256SUMS.txt"), "w", encoding="utf-8", newline="\n").write(
        "".join(f"{sha(open(os.path.join(d, n), 'rb').read())}  ./{n}\n" for n in names))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--root", required=True)
    ap.add_argument("--parts", required=True)
    ap.add_argument("--canon-dir", help="use an already staged canon (produce mode) for the kit")
    ap.add_argument("--packs-into", action="append", default=[], help="copy the recovered packs into this directory")
    a = ap.parse_args()
    parts = a.parts.split(",")
    root = os.path.abspath(a.root)
    if "packs" in parts:
        pk = os.path.join(root, "packs")
        for k in ("bb.materials.core@1.0.1", "bb.assets.interior@1.0.1"):
            recover(k, pk)
        check(pk, sums_env("PACK_CANONICAL_SUMS"), "PACK_CANONICAL_SUMS")
        for d in a.packs_into:
            os.makedirs(d, exist_ok=True)
            for n in os.listdir(pk):
                shutil.copy2(os.path.join(pk, n), d)
            if os.path.exists(os.path.join(d, "SHA256SUMS.txt")):
                check_sumsfile(d)
    if "canon" in parts:
        c = os.path.join(root, "canon")
        for k in ("bb.director@0.8.2", "bb.materials.core@1.0.1", "bb.assets.interior@1.0.1"):
            recover(k, c)
        recover("fixture/director-combined-index/v0.8.2", c, unflatten=True)
        for n in ("packages.json", "SHA256SUMS.txt"):
            os.replace(os.path.join(c, "index", n), os.path.join(c, n))
        os.rmdir(os.path.join(c, "index"))
        check(c, sums_env("CANON_SUMS") + sums_env("PACK_CANONICAL_SUMS"), "CANON_SUMS+PACK_CANONICAL_SUMS")
        check_sumsfile(c)
    if "rt" in parts:
        s = os.path.join(root, "rtsrc")
        recover("bb.director.gpu.r3d@0.7.0", os.path.join(s, "gpu"))
        recover("fixture/bb.director.gpu.r3d-test-doubles/r1", s, unflatten=True)
        check(os.path.join(s, "gpu"), sums_env("RT_SUMS"), "RT_SUMS")
        check(os.path.join(s, "fake"), sums_env("FAKE_SUMS"), "FAKE_SUMS")
        check_sumsfile(os.path.join(s, "gpu")); check_sumsfile(os.path.join(s, "fake"))
        for sub, src in (("rt", "gpu"), ("fake", "fake")):   # same selection as the engine job's dist/rt and dist/fake
            d = os.path.join(root, "tk", sub); os.makedirs(d, exist_ok=True)
            for n in os.listdir(os.path.join(s, src)):
                if n.startswith(("bb.director.gpu.r3d-0.7.0.", "bb.director.gpu.r3d-0.7.1-test.1.")) or n == "packages.json":
                    shutil.copy2(os.path.join(s, src, n), d)
            write_sums(d)
    if "kit" in parts:
        c = a.canon_dir or os.path.join(root, "canon")
        k = os.path.join(root, "kit"); os.makedirs(k, exist_ok=True)
        for n in os.listdir(c):
            shutil.copy2(os.path.join(c, n), k)
        g = os.path.join(root, "rtsrc", "gpu")
        for n in os.listdir(g):
            if n.startswith("bb.director.gpu.r3d-0.7.0."):
                shutil.copy2(os.path.join(g, n), k)
        idx = json.load(open(os.path.join(k, "packages.json"), encoding="utf-8"))
        row = [p for p in json.load(open(os.path.join(g, "packages.json"), encoding="utf-8"))["packages"]
               if p["id"] == "bb.director.gpu.r3d" and p["version"] == "0.7.0"]
        assert len(row) == 1 and row[0]["archive_sha256"] == "12d4c0a49ff901261af81dd147184a7d7acba899aedb1c57682bf24b51a6e10b", row
        idx["packages"].append(row[0])
        json.dump(idx, open(os.path.join(k, "packages.json"), "w", encoding="utf-8"), indent=1)
        os.remove(os.path.join(k, "SHA256SUMS.txt")); write_sums(k)
        print("kit: canonical combined engine + packs 1.0.1 + optional runtime 0.7.0 (12d4c0a4), staged locally")
    if "subtitle" in parts:   # BB-PRODUCT-INT04: same store, same verification; layout = kit/packages of the accepted kit
        d = os.path.join(root, "subtitle", "packages")
        for k in ("bb.subtitle@1.1.0", "bb.tpl.core@1.0.0", "font.base@1.0.0"):
            recover(k, d)
        check(d, sums_env("SUBTITLE_SUMS"), "SUBTITLE_SUMS")
        if sorted(os.listdir(d)) != sorted(n for _, n in sums_env("SUBTITLE_SUMS")):
            raise SystemExit(f"FAIL subtitle: staged set {sorted(os.listdir(d))} != SUBTITLE_SUMS")
    if "media" in parts:      # BB-PRODUCT-INT04: issued Media/ASR identities in the issued-artifact layout (never rebuilt)
        m = os.path.join(root, "media")
        recover("runtime.ffmpeg-min@8.1.4-bb.4", os.path.join(m, "packages", "runtime.ffmpeg-min"))
        recover("module.media@1.1.1", os.path.join(m, "packages", "module.media"))
        check(m, sums_env("MEDIA_SUMS"), "MEDIA_SUMS")
        a = os.path.join(root, "asr")
        recover("module.asr@1.1.0", os.path.join(a, "module.asr"))
        check(a, sums_env("ASR_SUMS"), "ASR_SUMS")
    if "hist081" in parts:
        h = os.path.join(root, "hist081")
        recover("bb.director@0.8.1", h)
        check(h, sums_env("HIST_081_SUMS"), "HIST_081_SUMS")
    print(f"RESTRICTED RECOVERY OK ({','.join(parts)}): Draft Releases -> this job's workspace only; no artifact, cache or log holds package bytes")


if __name__ == "__main__":
    main()
