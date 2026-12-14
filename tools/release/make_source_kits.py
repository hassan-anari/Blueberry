#!/usr/bin/env python3
"""PRV-R03-D01: build the corresponding-source kits of packaging/distribution/source-kits.v1.json (stdlib + git; cargo
for a kit with cargo_vendor). Publisher-side / CI tooling, never part of the product.

  python tools/release/make_source_kits.py --out DIR [--kit ID@VER ...] [--repo .]

Each kit is <id>-<ver>.corresponding-source.tar.gz (deterministic: sorted entries, mtime 0, uid/gid 0, gzip mtime 0)
with a sibling .json record (every component's origin, exact commit or digest, licence, file count, SHA-256 of its
deterministic tar). Components:
  blueberry/      `git archive` of THIS repository at the revision that produced the binary (the listed paths)
  upstream/<n>/   each upstream at its exact commit (fetched by commit, the fetched commit verified), optional sparse paths;
                  or an archive verified against its published SHA-1/SHA-256 and kept byte-identical
  cargo-vendor/   `cargo vendor --locked` of the Cargo.lock at the revision (statically linked crates)
  README          what the kit is for and how to rebuild / relink (from the kit's readme template)
A pin that cannot be fetched or does not verify fails the kit; nothing partial is written."""
import argparse, gzip, hashlib, io, json, os, shutil, subprocess, sys, tarfile, tempfile, urllib.request, zipfile

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
SPEC = os.path.join(ROOT, "packaging", "distribution", "source-kits.v1.json")
READMES = {
 "FFMPEG-SOURCE.md": """# runtime.ffmpeg-min {ver} - corresponding source (LGPL-2.1-or-later)

The six FFmpeg DLLs of this package are the Library (FFmpeg n8.1.4, LGPL-2.1-or-later, configured WITHOUT --enable-gpl,
--enable-nonfree or --enable-version3; the exact configure line is licenses/CONFIGURE_FLAGS.txt inside the package and is
embedded in avutil-60.dll). They statically contain the libraries under upstream/ (FriBidi is LGPL-2.1-or-later; the
others are permissive and listed with their licences in the package's licenses/ folder).

Rebuild: blueberry/engines/media/ffmpeg/build_ffmpeg.sh is the script used (revision {rev}); it clones each source at the
pins of blueberry/engines/media/ffmpeg/deps.lock - the same commits shipped here under upstream/. Toolchain: MSYS2
UCRT64 per blueberry/tools/ci/msys2-ucrt64.lock. The DLLs are separate, replaceable files: a modified build with the same
DLL names and exports replaces them in the package folder (module.media loads them by name).

Codec patents are a separate matter from this copyright licence; this kit does not grant or claim any patent licence.
""",
 "RELINK.md": """# {id} {ver} - relinking bb_subtitle.dll with a modified GNU FriBidi (LGPL-2.1-or-later s6)

bb_subtitle.dll links GNU FriBidi 1.0.16 statically. This kit holds the complete source of bb_subtitle.dll (blueberry/,
revision {rev}) and of FriBidi and the other statically linked libraries (upstream/), so you can modify FriBidi and
build a new bb_subtitle.dll:

  1. MSYS2 UCRT64 with the packages of blueberry/tools/ci/msys2-ucrt64.lock, plus git, make, meson 1.9.1.
  2. Modify upstream/fribidi as you wish.
  3. bash relink.sh <outdir>   -> <outdir>/build/bb_subtitle.dll (exports bbf_module_entry only). relink.sh uses only
     this kit (no network): the text stack is built by the producing revision's build_textdeps.sh from upstream/, then
     the module by blueberry/engines/subtitle/CMakeLists.txt.
  4. Replace bb_subtitle.dll in the installed package folder for your own use (the package signature then no longer
     matches: Blueberry treats a changed package as damaged until reinstalled; your modified copy is yours to run).

The procedure is exercised in CI by .github/workflows/prv-r03-compliance.yml (relink job) with a marked FriBidi change.
""",
 "GPL-SOURCE.md": """# module.asr {ver} - Corresponding Source (GPL-3.0-or-later)

bb_asr.dll is distributed under GPL-3.0-or-later (it links tinyasr, GPL-3.0-or-later). This kit is its Corresponding
Source: blueberry/engines/asr at revision {rev} (Cargo.toml, Cargo.lock, src, build scripts), upstream/tinyasr at its pin,
and cargo-vendor/ with every crate of Cargo.lock. Build: rustup toolchain per blueberry/engines/asr (rust-version), target
x86_64-pc-windows-msvc, `cargo build --release --locked` in blueberry/engines/asr with tinyasr placed at _deps/tinyasr and
`--config 'source.crates-io.replace-with="vendored"' --config 'source.vendored.directory="../../cargo-vendor"'`.
System Libraries (GPL-3.0 s1): the Rust standard library and the MSVC C runtime shipped with the compiler are not part of
the Corresponding Source.
""",
 "MPL-SOURCE.md": """# runtime.semantic-ort {ver} - Source Code Form for MPL-2.0 files

bb_onnxruntime_mt.dll is ONNX Runtime 1.32.0 (MIT) built with -DEIGEN_MPL2_ONLY; it contains Eigen (MPL-2.0). The Eigen
source at the exact archive ONNX Runtime pins (upstream/eigen, SHA-1 verified against onnxruntime cmake/deps.txt) is the
Source Code Form required by MPL-2.0 s3.2. onnxruntime's other dependencies are permissive; their notices are in the
package (licenses/ThirdPartyNotices-onnxruntime.txt). blueberry/ holds the first-party bbss_ort.dll provider source at
revision {rev}.
""",
}


RELINK_SH = r"""#!/usr/bin/env bash
# Rebuild bb_subtitle.dll from THIS kit only (no network), with the FriBidi tree in upstream/fribidi as you left it.
#   bash relink.sh OUTDIR        (MSYS2 UCRT64 shell; toolchain per blueberry/tools/ci/msys2-ucrt64.lock; git, make, meson)
# The kit's upstream trees stand in for the pinned clones (the kit record lists each one's commit and tar SHA-256);
# build_textdeps.sh is the producing revision's script, run unchanged except that its clone-and-pin step accepts the
# kit trees (marked .kit-source).
set -euo pipefail
KIT=$(cd "$(dirname "$0")" && pwd); OUT=$(mkdir -p "$1" && cd "$1" && pwd); WORK="$OUT/work"
mkdir -p "$WORK/src"
for n in zlib freetype fribidi harfbuzz libass; do
  rm -rf "$WORK/src/$n"; cp -r "$KIT/upstream/$n" "$WORK/src/$n"
  ( cd "$WORK/src/$n" && git init -q && git add -A && git -c user.name=kit -c user.email=kit@localhost commit -qm kit && touch .kit-source )
done
sed -e 's/\[ "\$got" = "\$commit" \] ||/[ -f "$dst\/.kit-source" ] || [ "$got" = "$commit" ] ||/' \
  "$KIT/blueberry/engines/subtitle/deps/build_textdeps.sh" > "$KIT/blueberry/engines/subtitle/deps/build_textdeps_kit.sh"
bash "$KIT/blueberry/engines/subtitle/deps/build_textdeps_kit.sh" "$OUT/textdeps" "$WORK"
mkdir -p "$OUT/deps/cjson"; rm -rf "$OUT/deps/cjson/cJSON-1.7.18"; cp -r "$KIT/upstream/cjson" "$OUT/deps/cjson/cJSON-1.7.18"
echo kit > "$OUT/deps/cjson/.ok"
TD="$OUT/textdeps"; command -v cygpath >/dev/null 2>&1 && TD=$(cygpath -m "$TD")
DC="$OUT/deps"; command -v cygpath >/dev/null 2>&1 && DC=$(cygpath -m "$DC")
cmake -S "$KIT/blueberry/engines/subtitle" -B "$OUT/build" -G Ninja -DCMAKE_BUILD_TYPE=Release -DBB_TEXTDEPS_DIR="$TD" -DBBS_DEPS_CACHE="$DC"
cmake --build "$OUT/build" --target bb_subtitle
ls -la "$OUT/build/bb_subtitle.dll"
"""


def run(cmd, cwd=None, env=None):
    r = subprocess.run(cmd, cwd=cwd, env=env, capture_output=True, text=True)
    if r.returncode:
        sys.exit(f"FAIL {' '.join(cmd)}: {r.stderr.strip()[-800:]}")
    return r.stdout


def extract_git(repo_url, commit, dest, prefix, paths, local_repo=None):
    tmp = tempfile.mkdtemp(prefix="kit-git-")
    try:
        if local_repo:
            g = local_repo
            if subprocess.run(["git", "-C", g, "cat-file", "-e", commit + "^{commit}"]).returncode:
                run(["git", "-C", g, "fetch", "-q", "--depth", "1", "origin", commit])
        else:
            g = tmp
            run(["git", "init", "-q", g])
            run(["git", "-C", g, "fetch", "-q", "--depth", "1", "--filter=blob:none" if paths else "--no-tags", repo_url, commit])
            got = run(["git", "-C", g, "rev-parse", "FETCH_HEAD"]).strip()
            if got != commit:
                sys.exit(f"FAIL {repo_url}: fetched {got}, pinned {commit}")
        data = subprocess.run(["git", "-C", g, "archive", "--format=tar", f"--prefix={prefix}/", commit] + (paths or []),
                              capture_output=True).stdout
        if not data:
            sys.exit(f"FAIL git archive {repo_url}@{commit} {paths}")
        tarfile.open(fileobj=io.BytesIO(data)).extractall(dest, filter="data")
        return hashlib.sha256(data).hexdigest(), sum(1 for m in tarfile.open(fileobj=io.BytesIO(data)) if m.isfile())
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


def det_targz(src_dir, out):
    buf = io.BytesIO()
    with tarfile.open(fileobj=buf, mode="w", format=tarfile.PAX_FORMAT) as t:
        for base, dirs, files in os.walk(src_dir):
            dirs.sort()
            for name in sorted(dirs) + sorted(files):
                full = os.path.join(base, name)
                rel = os.path.relpath(full, src_dir).replace(os.sep, "/")
                ti = t.gettarinfo(full, rel)
                ti.mtime = 0; ti.uid = ti.gid = 0; ti.uname = ti.gname = ""
                ti.mode = 0o755 if (ti.isdir() or (ti.mode & 0o111)) else 0o644
                if ti.isfile():
                    with open(full, "rb") as f:
                        t.addfile(ti, f)
                elif ti.isdir():
                    t.addfile(ti)
    with open(out, "wb") as f, gzip.GzipFile(fileobj=f, mode="wb", mtime=0, filename="") as g:
        g.write(buf.getvalue())


def build_kit(key, spec, all_spec, out, repo):
    kid, ver = key.split("@")
    up = spec["upstream"]
    if isinstance(up, str) and up.startswith("same-as:"):
        up = all_spec[up[len("same-as:"):]]["upstream"]
    work = tempfile.mkdtemp(prefix="kit-")
    rec = {"schema": "blueberry.source_kit.v1", "package": key, "obligation": spec["obligation"], "components": []}
    try:
        root = os.path.join(work, f"{kid}-{ver}-source")
        os.makedirs(root)
        bb = spec["blueberry"]
        h, n = extract_git(None, bb["revision"], root, "blueberry", bb["paths"], local_repo=repo)
        rec["components"].append({"name": "blueberry", "repo": "https://github.com/hassan-anari/Blueberry", "commit": bb["revision"],
                                  "paths": bb["paths"], "files": n, "tar_sha256": h, "license": "first-party (see package licence)"})
        for c in up:
            dest = os.path.join(root, "upstream")
            os.makedirs(dest, exist_ok=True)
            if "archive" in c:
                data = urllib.request.urlopen(urllib.request.Request(c["archive"], headers={"User-Agent": "bb-kit"}), timeout=300).read()
                if c.get("sha1") and hashlib.sha1(data).hexdigest() != c["sha1"]:
                    sys.exit(f"FAIL {c['name']}: archive SHA-1 differs from the pin")
                d = os.path.join(dest, c["name"]); os.makedirs(d, exist_ok=True)
                open(os.path.join(d, os.path.basename(c["archive"])), "wb").write(data)
                rec["components"].append({"name": c["name"], "archive": c["archive"], "sha1": c.get("sha1"), "sha256": hashlib.sha256(data).hexdigest(),
                                          "license": c["license"], "required": bool(c.get("required"))})
            else:
                h, n = extract_git(c["repo"], c["commit"], dest, c["name"], c.get("paths"))
                rec["components"].append({"name": c["name"], "repo": c["repo"], "commit": c["commit"], "paths": c.get("paths"), "files": n,
                                          "tar_sha256": h, "license": c["license"], "required": bool(c.get("required"))})
        if spec.get("cargo_vendor"):
            cv = spec["cargo_vendor"]
            mdir = os.path.join(root, "blueberry", os.path.dirname(cv["manifest"]))
            tdir = os.path.join(root, "blueberry", cv["requires_tinyasr_at"])
            os.makedirs(os.path.dirname(tdir), exist_ok=True)
            shutil.copytree(os.path.join(root, "upstream", "tinyasr"), tdir)
            run(["cargo", "vendor", "--locked", "--versioned-dirs", os.path.join(root, "cargo-vendor")], cwd=mdir)
            shutil.rmtree(tdir)
            crates = sorted(os.listdir(os.path.join(root, "cargo-vendor")))
            rec["components"].append({"name": "cargo-vendor", "lock": cv["manifest"].replace("Cargo.toml", "Cargo.lock"), "crates": crates})
        if spec.get("readme"):
            txt = READMES[spec["readme"]].format(id=kid, ver=ver, rev=bb["revision"])
            open(os.path.join(root, spec["readme"]), "w", encoding="utf-8").write(txt)
            if spec["readme"] == "RELINK.md":
                with open(os.path.join(root, "relink.sh"), "w", encoding="utf-8", newline="\n") as f:
                    f.write(RELINK_SH)
                os.chmod(os.path.join(root, "relink.sh"), 0o755)
        missing = [c["name"] for c in rec["components"] if c.get("required") and not (c.get("files") or c.get("sha256"))]
        if missing:
            sys.exit(f"FAIL {key}: required components empty: {missing}")
        name = f"{kid}-{ver}.corresponding-source.tar.gz"
        det_targz(work, os.path.join(out, name))
        rec["kit"] = name
        rec["kit_sha256"] = hashlib.sha256(open(os.path.join(out, name), "rb").read()).hexdigest()
        rec["kit_bytes"] = os.path.getsize(os.path.join(out, name))
        json.dump(rec, open(os.path.join(out, name.replace(".tar.gz", ".json")), "w"), indent=1)
        print(f"KIT {key}: {name} {rec['kit_bytes']} B sha256 {rec['kit_sha256']}")
        return rec
    finally:
        shutil.rmtree(work, ignore_errors=True)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--out", required=True)
    ap.add_argument("--kit", action="append")
    ap.add_argument("--repo", default=ROOT)
    a = ap.parse_args()
    spec = json.load(open(SPEC, encoding="utf-8"))["kits"]
    os.makedirs(a.out, exist_ok=True)
    recs = [build_kit(k, spec[k], spec, a.out, a.repo) for k in (a.kit or list(spec))]
    json.dump({"schema": "blueberry.source_kits_run.v1", "kits": recs}, open(os.path.join(a.out, "source-kits-run.json"), "w"), indent=1)
    print(f"SOURCE KITS OK: {len(recs)}")


if __name__ == "__main__":
    main()
