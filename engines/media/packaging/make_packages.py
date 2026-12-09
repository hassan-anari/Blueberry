#!/usr/bin/env python3
"""Builds the two independently installable optional packages and the owner test bundle (G-MEDIA, PH06-G01).

    make_packages.py --ffmpeg-prefix DIR --module bb_media.dll --harness bbmedia_harness.exe --out DIST
                     [--fixtures DIR] [--source-sha SHA] [--run-url URL]

Outputs (DIST):
  packages/runtime.ffmpeg-min/   runtime.ffmpeg-min-<v>.manifest.json (+ .sig), runtime.ffmpeg-min-<v>.zip
  packages/module.media/         module.media-<v>.manifest.json (+ .sig), module.media-<v>.zip
  bundle/G-MEDIA-harness-win64/  extracted runtime + module + harness + scripts + fixtures (unsigned engineering bundle)
  test-trust.json                fixture key id + public key (key derived from a PUBLIC seed; never a production root)
  SIZES.json, SHA256SUMS.txt

Package manifests follow packaging/manifests/package-manifest.v1.md (schema 1) and are signed as the trust policy says:
Ed25519 over "blueberry.package-manifest.v1\\n" + exact manifest bytes, envelope {"alg","key_id","sig"}. The key id
starts with "test-", which every production build refuses (F-04). No production key exists or is created here.
"""
import argparse, hashlib, io, json, os, shutil, sys, zipfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ed25519_ref  # noqa: E402

RUNTIME_ID, RUNTIME_VERSION = "runtime.ffmpeg-min", "8.1.4-bb.3"
MODULE_ID, MODULE_VERSION = "module.media", "1.0.1"
RUNTIME_DLLS = ["avcodec-62.dll", "avformat-62.dll", "avfilter-11.dll", "avutil-60.dll", "swresample-6.dll", "swscale-9.dll"]
DOMAIN = b"blueberry.package-manifest.v1"
TEST_KEY_ID = "test-g-media-native"
TEST_SEED = hashlib.sha256(b"blueberry.test-fixture.g-media.native.v1 (public seed, test signing only)").digest()


def sha256(b):
    return hashlib.sha256(b).hexdigest()


def zip_payload(files):
    """deterministic deflated ZIP of {relpath: bytes} (fixed timestamps, sorted)"""
    buf = io.BytesIO()
    with zipfile.ZipFile(buf, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        for rel in sorted(files):
            zi = zipfile.ZipInfo(rel, date_time=(2026, 12, 9, 0, 0, 0))
            zi.compress_type = zipfile.ZIP_DEFLATED
            zi.external_attr = 0o644 << 16
            z.writestr(zi, files[rel])
    return buf.getvalue()


def build_package(outdir, pid, version, kind, title, license_id, entry, files, extra):
    os.makedirs(outdir, exist_ok=True)
    archive = zip_payload(files)
    aname = f"{pid}-{version}.zip"
    open(os.path.join(outdir, aname), "wb").write(archive)
    inventory = [{"path": rel, "sha256": sha256(files[rel]), "bytes": len(files[rel])} for rel in sorted(files)]
    m = {"schema": 1, "id": pid, "version": version, "kind": kind, "title": title, "license": license_id,
         "signing_class": "native", "platforms": ["windows-x64"], "core_api": {"min": 1, "max": 1}, "module_abi": 1,
         "entry": entry}
    m.update(extra)
    m["archive"] = {"url": aname, "sha256": sha256(archive), "bytes": len(archive), "unpacked_bytes": sum(len(v) for v in files.values())}
    m["files"] = inventory
    mbytes = (json.dumps(m, indent=1, ensure_ascii=False) + "\n").encode("utf-8")
    mname = f"{pid}-{version}.manifest.json"
    open(os.path.join(outdir, mname), "wb").write(mbytes)
    sig = ed25519_ref.sign(TEST_SEED, DOMAIN + b"\n" + mbytes)
    assert ed25519_ref.verify(ed25519_ref.public_key(TEST_SEED), DOMAIN + b"\n" + mbytes, sig)
    env = {"alg": "ed25519", "key_id": TEST_KEY_ID, "sig": sig.hex()}
    open(os.path.join(outdir, mname + ".sig"), "w").write(json.dumps(env) + "\n")
    check_manifest(m, files)
    return {"id": pid, "version": version, "archive": aname, "archive_bytes": len(archive), "archive_sha256": sha256(archive),
            "installed_bytes": m["archive"]["unpacked_bytes"], "manifest_sha256": sha256(mbytes), "files": len(files)}


def check_manifest(m, files):
    """mirror of the src/packages/pkg_manifest.c rules that apply to native packages (the C parser stays authoritative;
    CI additionally imports the packages with the real D-PACKAGES test-trust build)"""
    allowed = {"schema", "id", "version", "kind", "title", "description", "license", "signing_class", "platforms", "core_api",
               "module_abi", "locales", "capabilities", "dependencies", "archive", "files", "entry", "source", "provenance"}
    assert set(m) <= allowed, set(m) - allowed
    assert m["signing_class"] == "native" and m["kind"] in ("native_module", "runtime")
    assert m["entry"] in files and m["module_abi"] == 1 and "any" not in m["platforms"]
    assert sum(f["bytes"] for f in m["files"]) == m["archive"]["unpacked_bytes"]
    folded = [f["path"].lower() for f in m["files"]]
    assert len(set(folded)) == len(folded)
    for f in m["files"]:
        p = f["path"]
        assert p and not p.startswith("/") and "\\" not in p and ".." not in p.split("/") and ":" not in p, p
    assert isinstance(m["source"], (str, dict)) and isinstance(m["provenance"], dict)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--ffmpeg-prefix", required=True)
    ap.add_argument("--module", required=True)
    ap.add_argument("--harness", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--fixtures")
    ap.add_argument("--source-sha", default="unknown")
    ap.add_argument("--run-url", default="")
    ap.add_argument("--engine-dir", default=os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
    a = ap.parse_args()
    out = os.path.abspath(a.out)
    if os.path.exists(out):
        shutil.rmtree(out)
    eng = os.path.abspath(a.engine_dir)
    share = os.path.join(a.ffmpeg_prefix, "share", "blueberry")

    # ---- runtime.ffmpeg-min: exactly the six FFmpeg DLLs + licences/provenance (no import libs, no tools)
    rt = {}
    for dll in RUNTIME_DLLS:
        rt["bin/" + dll] = open(os.path.join(a.ffmpeg_prefix, "bin", dll), "rb").read()
    extra_bin = sorted(f for f in os.listdir(os.path.join(a.ffmpeg_prefix, "bin")) if f.lower().endswith(".dll") and f not in RUNTIME_DLLS)
    assert not extra_bin, f"unexpected DLLs in the FFmpeg prefix: {extra_bin}"
    for f in sorted(os.listdir(share)):
        if f.startswith("LICENSE-") or f in ("SOURCES.txt", "CONFIGURE_FLAGS.txt"):
            rt["licenses/" + f] = open(os.path.join(share, f), "rb").read()
    toolchain_lic = os.path.join(eng, "packaging", "licenses")   # statically linked libstdc++/libgcc/winpthreads (R6)
    for f in sorted(os.listdir(toolchain_lic)):
        rt["licenses/toolchain/" + f] = open(os.path.join(toolchain_lic, f), "rb").read()
    rt["licenses/NOTICE.txt"] = (
        "runtime.ffmpeg-min " + RUNTIME_VERSION + " - shared optional FFmpeg runtime for Blueberry engines.\n"
        "FFmpeg n8.1.4 (b591b1fc0f69af869a2462963b96ef8aeeb456b6), LGPL-2.1-or-later, built from pinned sources by\n"
        "engines/media/ffmpeg/build_ffmpeg.sh with the configuration in CONFIGURE_FLAGS.txt (no GPL, no nonfree, no\n"
        "version3, no network protocols). Statically included libraries and their licences: SOURCES.txt and LICENSE-*.\n"
        "The DLLs also contain statically linked toolchain runtime code: libstdc++ and libgcc (GPL-3.0 with the GCC Runtime\n"
        "Library Exception 3.1) and mingw-w64 winpthreads (MIT-style notice): texts in licenses/toolchain/.\n"
        "The FFmpeg libraries are separate, replaceable DLLs. Corresponding source: the pinned upstream tags listed in\n"
        "SOURCES.txt plus the build script at the Blueberry source revision " + a.source_sha + ".\n"
        "Release obligations (written offer / source mirror, codec patent review) remain open (DEPENDENCY_REGISTER.md).\n").encode()
    src = {"repository": "https://github.com/hassan-anari/Blueberry", "revision": a.source_sha,
           "build_script": "engines/media/ffmpeg/build_ffmpeg.sh", "ffmpeg": "n8.1.4 b591b1fc0f69af869a2462963b96ef8aeeb456b6"}
    prov = {"builder": "GitHub Actions windows-2025, MSYS2 UCRT64 GCC", "run": a.run_url, "signing": "test fixture key (engineering only)"}
    rinfo = build_package(os.path.join(out, "packages", RUNTIME_ID), RUNTIME_ID, RUNTIME_VERSION, "runtime",
                          "Shared minimal FFmpeg runtime", "LGPL-2.1-or-later", "bin/avutil-60.dll", rt,
                          {"description": "Six FFmpeg n8.1.4 DLLs shared by media@1 (and later render@1/subtitle@1). Not a module: "
                                          "'entry' names a runtime DLL only because schema 1 requires one for the native class.",
                           "source": src, "provenance": prov})

    # ---- module.media: the module DLL + its engine manifest (blueberry.engine_manifest.v1) + notice
    engine_manifest = json.load(open(os.path.join(eng, "packaging", "engine_manifest.json"), encoding="utf-8"))
    mod = {"bb_media.dll": open(a.module, "rb").read(),
           "engine_manifest.json": (json.dumps(engine_manifest, indent=1) + "\n").encode(),
           "licenses/NOTICE.txt": ("module.media " + MODULE_VERSION + " - Blueberry Media Engine (media@1), source revision " + a.source_sha +
                                   ".\nLinks dynamically to runtime.ffmpeg-min " + RUNTIME_VERSION + " (LGPL-2.1-or-later, see that package).\n"
                                   "Contains statically linked libgcc code (GPL-3.0 with the GCC Runtime Library Exception 3.1): licenses/toolchain/.\n").encode(),
           "licenses/toolchain/LICENSE-GPL-3.0.txt": open(os.path.join(eng, "packaging", "licenses", "LICENSE-GPL-3.0.txt"), "rb").read(),
           "licenses/toolchain/LICENSE-GCC-RUNTIME-EXCEPTION-3.1.txt": open(os.path.join(eng, "packaging", "licenses", "LICENSE-GCC-RUNTIME-EXCEPTION-3.1.txt"), "rb").read()}
    minfo = build_package(os.path.join(out, "packages", MODULE_ID), MODULE_ID, MODULE_VERSION, "native_module",
                          "Blueberry Media Engine", "LicenseRef-Blueberry-pending", "bb_media.dll", mod,
                          {"description": "media@1: probe, open, seek, read_audio, read_video, close (bbf_media_v1).",
                           "capabilities": ["media@1"], "dependencies": [{"id": RUNTIME_ID, "version": "=" + RUNTIME_VERSION}],
                           "source": src, "provenance": prov})

    # ---- owner test bundle (unsigned engineering harness; extracted payloads in the product directory shape)
    b = os.path.join(out, "bundle", "G-MEDIA-harness-win64")
    for rel, data in rt.items():
        os.makedirs(os.path.dirname(os.path.join(b, "runtime.ffmpeg-min", rel)), exist_ok=True)
        open(os.path.join(b, "runtime.ffmpeg-min", rel), "wb").write(data)
    for rel, data in mod.items():
        os.makedirs(os.path.dirname(os.path.join(b, "module.media", rel)), exist_ok=True)
        open(os.path.join(b, "module.media", rel), "wb").write(data)
    os.makedirs(os.path.join(b, "harness"), exist_ok=True)
    shutil.copy2(a.harness, os.path.join(b, "harness", "bbmedia_harness.exe"))
    for f in os.listdir(os.path.join(eng, "packaging", "bundle")):   # Windows text files: CRLF
        txt = open(os.path.join(eng, "packaging", "bundle", f), "rb").read().replace(b"\r\n", b"\n").replace(b"\n", b"\r\n")
        open(os.path.join(b, f), "wb").write(txt)
    shutil.copy2(os.path.join(eng, "tests", "gen_fixtures.py"), os.path.join(b, "harness", "gen_fixtures.py"))
    if a.fixtures and os.path.isdir(a.fixtures):
        shutil.copytree(a.fixtures, os.path.join(b, "fixtures"))

    pub = ed25519_ref.public_key(TEST_SEED).hex()
    json.dump({"key_id": TEST_KEY_ID, "public_key_hex": pub, "allow": "native",
               "seed": "sha256('blueberry.test-fixture.g-media.native.v1 (public seed, test signing only)')",
               "note": "fixture key for D-PACKAGES test-trust builds only; refused by every production build (F-04)"},
              open(os.path.join(out, "test-trust.json"), "w"), indent=1)

    def tree_bytes(d):
        return sum(os.path.getsize(os.path.join(r, f)) for r, _, fs in os.walk(d) for f in fs)
    sizes = {"runtime.ffmpeg-min": rinfo, "module.media": minfo,
             "bundle_installed_bytes": tree_bytes(b),
             "runtime_dlls": {d: len(rt["bin/" + d]) for d in RUNTIME_DLLS}, "module_dll_bytes": len(mod["bb_media.dll"])}
    json.dump(sizes, open(os.path.join(out, "SIZES.json"), "w"), indent=1)
    with open(os.path.join(out, "SHA256SUMS.txt"), "w") as s:
        for r, _, fs in os.walk(os.path.join(out, "packages")):
            for f in sorted(fs):
                pth = os.path.join(r, f)
                s.write(f"{sha256(open(pth, 'rb').read())}  {os.path.relpath(pth, out).replace(os.sep, '/')}\n")
    print(json.dumps(sizes, indent=1))


if __name__ == "__main__":
    main()
