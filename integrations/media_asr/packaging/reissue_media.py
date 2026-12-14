#!/usr/bin/env python3
"""PH06-GH02 Media adoption (CR-002 IMPLEMENTATION_PLAN 4.1): new immutable package identities for native contract 1.5.0.

    reissue_media.py --pins tests/pins.json --accepted DIR --module bb_media.dll --out DIST
                     [--source-sha SHA] [--run-url URL] [--system32 C:/Windows/System32]

  --accepted  the accepted G-MEDIA-packages-win64 artifact (Media PR #39 run 48328783730): runtime.ffmpeg-min 8.1.4-bb.3
              and module.media 1.0.2, verified here byte for byte against tests/pins.json (manifest, signature, archive,
              every payload file) before anything is reused.
  --module    bb_media.dll 1.1.0 built from engines/media at this branch's source (media@1 minor 1: reader cancel).

Outputs (DIST/packages/<id>/, same layout and signing scheme as engines/media/packaging/make_packages.py, whose
build_package() is reused unmodified):
  runtime.ffmpeg-min 8.1.4-bb.4  kind runtime, entry runtime.manifest.json (OD-3), unload_policy process (RUNTIME_TRUST §6).
                                 The six FFmpeg DLLs and every licence file are the ACCEPTED 8.1.4-bb.3 bytes (no FFmpeg
                                 rebuild; QA-N4 resolved by re-issuing exactly the run 48328783730 build). New bytes:
                                 runtime.manifest.json and licenses/NOTICE.txt only -> new immutable version (Amendment C).
  module.media 1.1.0             new bb_media.dll + engine manifest (table_min_size 72, feature reader_cancel), dependency
                                 runtime.ffmpeg-min =8.1.4-bb.4 (load-time runtime, leased before the module is mapped).
Neither accepted identity (8.1.4-bb.3, 1.0.2) is modified or reused for different bytes.
The runtime manifest's load order is derived from the DLL import graph (dependencies first) and system_imports is
exactly the set of non-closure, non-API-set imports of the six DLLs (PE import + delay-import tables), each checked to
exist in --system32 when given and never a Visual C++ runtime name. Engineering test trust only (test-g-media-native,
public seed): never a production key, never a production catalogue entry.
"""
import argparse, hashlib, io, json, os, struct, sys, zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.abspath(os.path.join(HERE, "..", "..", ".."))
sys.path.insert(0, os.path.join(REPO, "engines", "media", "packaging"))
import make_packages as mp  # noqa: E402  (build_package / signing reused unmodified)
import ed25519_ref  # noqa: E402

OLD_RT, NEW_RT = "8.1.4-bb.3", "8.1.4-bb.4"
# runtime.ffmpeg-min 8.1.4-bb.4 was ISSUED by the Media checkpoint run; every later build must reproduce exactly those
# signed manifest bytes (immutability), so its source/provenance record names the issuing revision and run
RT_ISSUE_REVISION = "cc34052a5c1b6e07d7f718be12a8f1acde5d6732"
RT_ISSUE_RUN = "https://github.com/hassan-anari/Blueberry/actions/runs/48573437112"
RT_ISSUED_MANIFEST_SHA256 = "9d9eb3eef6bc64d22f837c86892b0b533f24563734ba0908f5badf251eac816f"
OLD_MOD, NEW_MOD = "1.0.2", "1.1.1"   # 1.1.0 = the Stage 1 checkpoint identity (run 48573437112), never reused
# PH06-GH-R03 C-1: module.media 1.1.1 was ISSUED by run 48585386164 @ 3ed2ee57 (artifact 16423014801, accepted by
# PH06-GH-QA02). Same rule as the runtime: its manifest/NOTICE name the issuing revision and run, never the current
# checkout, and every later build must reproduce the issued manifest bytes (bb_media.dll is linked without a PE
# timestamp and is byte-reproducible) or the re-issue is refused.
MOD_ISSUE_REVISION = "3ed2ee578afb430edf7382e5d774ff523a6a0c23"
MOD_ISSUE_RUN = "https://github.com/hassan-anari/Blueberry/actions/runs/48585386164"
MOD_ISSUED_MANIFEST_SHA256 = "589837560a54d20443ad09f4d2d4350a8ed37907cafd35949ea2bb628e0ccd18"
MOD_ISSUED_ENTRY_SHA256 = "70ae9d21727ee9885c6d40f1d3656391cb81b93e28d8a64e650024f3e5efb4e3"
# the six accepted FFmpeg DLLs (runtime 8.1.4-bb.3 run 48328783730 == 8.1.4-bb.4 payload); any other byte is refused
ACCEPTED_FFMPEG_DLL_SHA256 = {
    "bin/avcodec-62.dll": "67647544a7b46136036903df8eb3f3990dd047985c96a9d2bf270d31cf2e2253",
    "bin/avfilter-11.dll": "6e2b482490fb5f166cda46cf3cbc44341ebfb0b63672743b8c65f434339aa2bc",
    "bin/avformat-62.dll": "b6d657357b097537fdd8c198ad603b1a99f4dd6a00c82afb01ee4e0d972a7827",
    "bin/avutil-60.dll": "d4edb8fab9749ed30d3721a46220a3c8e05c51b60b270ece7a4c3d9e85d9a2f2",
    "bin/swresample-6.dll": "12cd2c247472853062c30fb15a71eac13fba7594179fc3347ebb841535c4d92a",
    "bin/swscale-9.dll": "cb3f8e077a0d197c9b1c16c386dd41e08b89e3343361fcd14d086246f3e5caea",
}
DOMAIN = b"blueberry.package-manifest.v1"
VCRT = ("vcruntime", "msvcp", "concrt", "vccorlib", "vcomp", "mfc")


def sha(b):
    return hashlib.sha256(b).hexdigest()


def fail(msg):
    sys.exit("reissue_media: " + msg)


# ------------------------------------------------------------------ PE imports (import + delay-import directories)
def pe_imports(img):
    if img[:2] != b"MZ":
        fail("not a PE image")
    pe = struct.unpack_from("<I", img, 0x3C)[0]
    if img[pe:pe + 4] != b"PE\0\0":
        fail("bad PE signature")
    nsec = struct.unpack_from("<H", img, pe + 6)[0]
    optsz = struct.unpack_from("<H", img, pe + 20)[0]
    opt = pe + 24
    magic = struct.unpack_from("<H", img, opt)[0]
    if magic != 0x20B:
        fail("not PE32+ (x64)")
    ddir = opt + 112
    secs = []
    for i in range(nsec):
        s = opt + optsz + 40 * i
        vsz, va, rsz, raw = struct.unpack_from("<IIII", img, s + 8)
        secs.append((va, max(vsz, rsz), raw))

    def off(rva):
        for va, sz, raw in secs:
            if va <= rva < va + sz:
                return raw + rva - va
        fail("RVA outside sections")

    def cstr(rva):
        o = off(rva)
        return img[o:img.index(b"\0", o)].decode("ascii")

    names = []
    irva = struct.unpack_from("<I", img, ddir + 8 * 1)[0]
    if irva:
        o = off(irva)
        while True:
            d = struct.unpack_from("<IIIII", img, o)
            if not any(d):
                break
            names.append(cstr(d[3]))
            o += 20
    drva = struct.unpack_from("<I", img, ddir + 8 * 13)[0]
    if drva:
        o = off(drva)
        while True:
            d = struct.unpack_from("<IIIIIIII", img, o)
            if not any(d):
                break
            names.append(cstr(d[1]))
            o += 32
    return names


# ------------------------------------------------------------------ accepted package verification
def verify_accepted(pins, art, pid, version, cls_key):
    pin = next(p for p in pins["packages"] if p["id"] == pid and p["version"] == version)
    d = os.path.join(art, pin["artifact_path"])
    mbytes = open(os.path.join(d, f"{pid}-{version}.manifest.json"), "rb").read()
    sbytes = open(os.path.join(d, f"{pid}-{version}.manifest.json.sig"), "rb").read()
    zbytes = open(os.path.join(d, f"{pid}-{version}.zip"), "rb").read()
    if sha(mbytes) != pin["manifest_sha256"] or sha(sbytes) != pin["sig_sha256"]:
        fail(f"{pid} {version}: manifest/signature differ from the pinned accepted bytes")
    env = json.loads(sbytes)
    key = next(k for k in pins["test_keys"] if k["key_id"] == cls_key)
    if env["key_id"] != cls_key or not ed25519_ref.verify(bytes.fromhex(key["public_key_hex"]), DOMAIN + b"\n" + mbytes, bytes.fromhex(env["sig"])):
        fail(f"{pid} {version}: signature does not verify with {cls_key}")
    m = json.loads(mbytes)
    if sha(zbytes) != pin["archive_sha256"] or sha(zbytes) != m["archive"]["sha256"] or len(zbytes) != m["archive"]["bytes"]:
        fail(f"{pid} {version}: archive differs from the pin/manifest")
    files = {}
    with zipfile.ZipFile(io.BytesIO(zbytes)) as z:
        for n in z.namelist():
            files[n] = z.read(n)
    inv = {f["path"]: f for f in m["files"]}
    if set(inv) != set(files):
        fail(f"{pid} {version}: payload set differs from the signed inventory")
    for p, b in files.items():
        if sha(b) != inv[p]["sha256"] or len(b) != inv[p]["bytes"]:
            fail(f"{pid} {version}: {p} differs from the signed inventory")
    if sha(files[pin["entry"]]) != pin["entry_sha256"]:
        fail(f"{pid} {version}: entry differs from the pin")
    return m, files, {"manifest_sha256": sha(mbytes), "archive_sha256": sha(zbytes)}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--pins", required=True)
    ap.add_argument("--accepted", required=True)
    ap.add_argument("--module", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--source-sha", default="unknown")
    ap.add_argument("--run-url", default="")
    ap.add_argument("--system32")
    a = ap.parse_args()
    pins = json.load(open(a.pins, encoding="utf-8"))
    out = os.path.abspath(a.out)
    os.makedirs(out, exist_ok=True)

    rt_m, rt_files, rt_pin = verify_accepted(pins, a.accepted, "runtime.ffmpeg-min", OLD_RT, "test-g-media-native")
    mod_m, mod_files, mod_pin = verify_accepted(pins, a.accepted, "module.media", OLD_MOD, "test-g-media-native")

    # ---- runtime.ffmpeg-min 8.1.4-bb.4: accepted bytes + runtime.manifest.json + updated NOTICE
    libs = sorted(p for p in rt_files if p.lower().endswith(".dll"))
    if [os.path.basename(p) for p in libs] != sorted(mp.RUNTIME_DLLS):
        fail(f"runtime DLL set {libs} != {mp.RUNTIME_DLLS}")
    if {p: sha(rt_files[p]) for p in libs} != ACCEPTED_FFMPEG_DLL_SHA256:
        fail("the six FFmpeg DLLs differ from the accepted identities")
    base = {os.path.basename(p).lower(): p for p in libs}
    imports = {p: pe_imports(rt_files[p]) for p in libs}
    order, seen = [], set()

    def visit(p, stack=()):
        if p in seen:
            return
        if p in stack:
            fail("import cycle " + " -> ".join(stack + (p,)))
        for n in imports[p]:
            if n.lower() in base:
                visit(base[n.lower()], stack + (p,))
        seen.add(p)
        order.append(p)
    for p in libs:
        visit(p)
    sysimp = sorted({n.lower() for p in libs for n in imports[p]
                     if n.lower() not in base and not n.lower().startswith(("api-ms-win-", "ext-ms-win-"))})
    for n in sysimp:
        if n.startswith(VCRT) or (n.startswith("ucrtbase") and n.endswith("d.dll")):
            fail(f"{n} is a Visual C++ runtime name: never a system import")
        if a.system32 and not os.path.isfile(os.path.join(a.system32, n)):
            fail(f"system import {n} not present in {a.system32}")
    rtman = {"schema": "blueberry.runtime_manifest.v1", "runtime_id": "runtime.ffmpeg-min", "version": NEW_RT,
             "platform": "windows-x64",
             "libraries": [{"path": p, "role": "library"} for p in order],
             "interface": None, "system_imports": sysimp, "unload_policy": "process", "shadows_system": [],
             "provenance": {"reissue_of": f"runtime.ffmpeg-min {OLD_RT}", "reissue_of_manifest_sha256": rt_pin["manifest_sha256"],
                            "reissue_of_archive_sha256": rt_pin["archive_sha256"],
                            "library_sha256": {p: sha(rt_files[p]) for p in order},
                            "built_by": "Media PR #39 run 48328783730 (engines/media/ffmpeg/build_ffmpeg.sh); bytes unchanged"}}
    rt_new = {p: b for p, b in rt_files.items() if p != "licenses/NOTICE.txt"}
    rt_new["runtime.manifest.json"] = (json.dumps(rtman, indent=1) + "\n").encode()
    old_notice = rt_files["licenses/NOTICE.txt"].decode("utf-8")
    rt_new["licenses/NOTICE.txt"] = (
        f"runtime.ffmpeg-min {NEW_RT} - re-issue of runtime.ffmpeg-min {OLD_RT} (Media PR #39 run 48328783730) for native\n"
        "contract 1.5.0: identical FFmpeg DLLs and licence files; adds the signed runtime.manifest.json (load order, system\n"
        "imports, process unload policy). The notice of the re-issued build follows unchanged.\n\n" + old_notice).encode()
    src = {"repository": "https://github.com/hassan-anari/Blueberry", "revision": a.source_sha,
           "reissue_script": "integrations/media_asr/packaging/reissue_media.py",
           "ffmpeg": rt_m["source"]["ffmpeg"] if isinstance(rt_m.get("source"), dict) else "n8.1.4"}
    prov = {"builder": "GitHub Actions windows-2025 (re-issue; FFmpeg bytes from run 48328783730)", "run": a.run_url,
            "signing": "test fixture key (engineering only)"}
    rt_src = dict(src, revision=RT_ISSUE_REVISION)
    rt_prov = dict(prov, run=RT_ISSUE_RUN)
    rinfo = mp.build_package(os.path.join(out, "packages", "runtime.ffmpeg-min"), "runtime.ffmpeg-min", NEW_RT, "runtime",
                             "Shared minimal FFmpeg runtime", rt_m["license"], "runtime.manifest.json", rt_new,
                             {"description": "Six FFmpeg n8.1.4 DLLs leased and mapped only by the host (native contract 1.5.0, "
                                             "runtime library package). Not a module.",
                              "source": rt_src, "provenance": rt_prov})
    if rinfo["manifest_sha256"] != RT_ISSUED_MANIFEST_SHA256:
        fail(f"runtime.ffmpeg-min {NEW_RT} would differ from the issued identity ({rinfo['manifest_sha256']} != "
             f"{RT_ISSUED_MANIFEST_SHA256}): immutable versions are never re-issued with other bytes")

    # ---- module.media 1.1.0
    eng = json.load(open(os.path.join(REPO, "engines", "media", "packaging", "engine_manifest.json"), encoding="utf-8"))
    if eng["version"] != NEW_MOD:
        fail("engine_manifest.json version is not " + NEW_MOD)
    dll = open(a.module, "rb").read()
    if sha(dll) != MOD_ISSUED_ENTRY_SHA256:
        fail(f"bb_media.dll {sha(dll)} is not the issued module.media {NEW_MOD} entry {MOD_ISSUED_ENTRY_SHA256}: "
             "a different binary needs a new module.media version")
    mimp = sorted(n.lower() for n in pe_imports(dll))
    ff = [n for n in mimp if n in base]
    others = [n for n in mimp if n not in base and not n.startswith(("api-ms-win-", "ext-ms-win-"))]
    for n in others:
        if n.startswith(VCRT) or (a.system32 and not os.path.isfile(os.path.join(a.system32, n))):
            fail(f"bb_media.dll imports {n}: neither the runtime closure nor a System32 library")
    mod_new = {p: b for p, b in mod_files.items() if p not in ("bb_media.dll", "engine_manifest.json", "licenses/NOTICE.txt")}
    mod_new["bb_media.dll"] = dll
    # the 1.5.0 package manager reads the signed engine manifest as payload-root "engine.manifest.json" (pkg_engine.c,
    # N-12 activation obligations); the pre-1.5 package carried it as engine_manifest.json (informational only)
    mod_new["engine.manifest.json"] = (json.dumps(eng, indent=1) + "\n").encode()
    mod_new["licenses/NOTICE.txt"] = (
        f"module.media {NEW_MOD} - Blueberry Media Engine (media@1 minor 1, reader cancel), source revision {MOD_ISSUE_REVISION}.\n"
        f"Links dynamically to runtime.ffmpeg-min {NEW_RT} (LGPL-2.1-or-later, see that package).\n"
        "Contains statically linked libgcc code (GPL-3.0 with the GCC Runtime Library Exception 3.1): licenses/toolchain/.\n").encode()
    minfo = mp.build_package(os.path.join(out, "packages", "module.media"), "module.media", NEW_MOD, "native_module",
                             "Blueberry Media Engine", mod_m["license"], "bb_media.dll", mod_new,
                             {"description": "media@1 (minor 1): probe, open, seek, read_audio, read_video, close, cancel (bbf_media_v1).",
                              "capabilities": ["media@1"], "dependencies": [{"id": "runtime.ffmpeg-min", "version": "=" + NEW_RT}],
                              "source": dict(src, revision=MOD_ISSUE_REVISION), "provenance": dict(prov, run=MOD_ISSUE_RUN)})
    if minfo["manifest_sha256"] != MOD_ISSUED_MANIFEST_SHA256:
        fail(f"module.media {NEW_MOD} would differ from the issued identity ({minfo['manifest_sha256']} != "
             f"{MOD_ISSUED_MANIFEST_SHA256}): immutable versions are never re-issued with other bytes")
    unchanged = sorted(p for p in rt_new if p in rt_files and rt_new[p] == rt_files[p])
    rep = {"runtime.ffmpeg-min": rinfo, "module.media": minfo,
           "reissued_from": {"runtime.ffmpeg-min " + OLD_RT: rt_pin, "module.media " + OLD_MOD: mod_pin},
           "runtime_files_byte_identical_to_accepted": unchanged,
           "runtime_files_new": sorted(set(rt_new) - set(rt_files)),          # PH06-GH-R03: added files only
           "runtime_files_modified": sorted(p for p in rt_new if p in rt_files and rt_new[p] != rt_files[p]),
           "runtime_manifest": rtman, "module_imports": mimp, "module_ffmpeg_imports": ff, "module_system_imports": others,
           "runtime_imports": imports}
    json.dump(rep, open(os.path.join(out, "REISSUE.json"), "w"), indent=1)
    with open(os.path.join(out, "SHA256SUMS.txt"), "w") as s:
        for r, _, fs in sorted(os.walk(os.path.join(out, "packages"))):
            for f in sorted(fs):
                pth = os.path.join(r, f)
                s.write(f"{sha(open(pth, 'rb').read())}  {os.path.relpath(pth, out).replace(os.sep, '/')}\n")
    print(json.dumps({k: rep[k] for k in ("runtime.ffmpeg-min", "module.media", "runtime_files_new", "runtime_files_modified")}, indent=1))
    print("load order:", [os.path.basename(p) for p in order])
    print("system_imports:", sysimp)


if __name__ == "__main__":
    main()
