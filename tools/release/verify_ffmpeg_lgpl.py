#!/usr/bin/env python3
"""PRV-R03-D01 (D-R03-1): verify the copyright side of runtime.ffmpeg-min from its ISSUED bytes (stdlib only).

  python tools/release/verify_ffmpeg_lgpl.py --package DIR_OR_ZIP [--kit KIT.json] [--repo .] [--out report.json]

Checks (each a named result; exit 1 on any FAIL):
  C1 the configure line embedded in avutil (avutil_configuration) equals licenses/CONFIGURE_FLAGS.txt (prefix aside)
  C2 every flag of that line is produced by build_ffmpeg.sh at the producing revision (the script in the kit)
  C3 no --enable-gpl / --enable-nonfree / --enable-version3 / --enable-libx264 / --enable-libx265 / --enable-libfdk-aac
  C4 all six DLLs report "LGPL version 2.1 or later" (av*_license strings)
  C5 SOURCES.txt pins == engines/media/ffmpeg/deps.lock at the revision == the corresponding-source kit's commits
  C6 a licence text is shipped for every statically included library and the toolchain runtime
  C7 the codec inventory (decoders/encoders/hwaccels) is reported for the patent review - informational, never PASS/FAIL:
     patent exposure is NOT a copyright condition and is not cleared by this check"""
import argparse, io, json, os, re, shlex, subprocess, sys, zipfile

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
REV = "63c67513b0228d5a85bdbc7ff26d5acf16feb55e"
DLLS = ["avcodec-62.dll", "avfilter-11.dll", "avformat-62.dll", "avutil-60.dll", "swresample-6.dll", "swscale-9.dll"]
LICS = {"ffmpeg": "LICENSE-FFmpeg-LGPL-2.1.txt", "zlib": "LICENSE-zlib.txt", "freetype": "LICENSE-freetype.txt", "fribidi": "LICENSE-fribidi.txt",
        "harfbuzz": "LICENSE-harfbuzz.txt", "libass": "LICENSE-libass.txt", "dav1d": "LICENSE-dav1d.txt", "nv-codec-headers": "LICENSE-nv-codec-headers.txt",
        "amf": "LICENSE-amf.txt", "libvpl": "LICENSE-libvpl.txt"}


def files(src):
    if os.path.isdir(src):
        return lambda p: open(os.path.join(src, p), "rb").read()
    z = zipfile.ZipFile(src)
    return lambda p: z.read(p)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--package", required=True)
    ap.add_argument("--kit")
    ap.add_argument("--repo", default=ROOT)
    ap.add_argument("--out")
    a = ap.parse_args()
    rd = files(a.package)
    res, fails = {}, 0

    def r(k, ok, d):
        nonlocal fails
        res[k] = {"result": "PASS" if ok else "FAIL", "detail": d}
        fails += 0 if ok else 1
        print(f"{k} {'PASS' if ok else 'FAIL'} {d}")

    av = rd("bin/avutil-60.dll")
    m = re.search(rb"--prefix=[ -~]{20,4000}", av)
    emb = m.group(0).decode() if m else ""
    toks = shlex.split(emb)
    pref = next((t.split("=", 1)[1] for t in toks if t.startswith("--prefix=")), "")
    emb_flags = [t.replace(pref, "$PREFIX") if pref else t for t in toks if not t.startswith("--prefix")]
    cf = [l.strip() for l in rd("licenses/CONFIGURE_FLAGS.txt").decode().splitlines() if l.strip() and not l.startswith("--prefix")]
    r("C1.embedded_configuration_equals_CONFIGURE_FLAGS", emb_flags == cf, f"{len(emb_flags)} flags embedded, {len(cf)} in CONFIGURE_FLAGS.txt")
    script = subprocess.run(["git", "-C", a.repo, "show", f"{REV}:engines/media/ffmpeg/build_ffmpeg.sh"], capture_output=True, text=True).stdout
    def in_script(f):
        if f in script:
            return True
        k, _, v = f.partition("=")
        return bool(v) and (f'{k}="{v}"' in script or f"{k}='{v}'" in script)
    missing = [f for f in cf if not in_script(f)]
    r("C2.flags_produced_by_build_script_at_revision", bool(script) and not missing, f"build_ffmpeg.sh@{REV[:12]}; not found: {missing}")
    bad = [f for f in emb_flags if f in ("--enable-gpl", "--enable-nonfree", "--enable-version3") or f.startswith(("--enable-libx264", "--enable-libx265", "--enable-libfdk"))]
    r("C3.no_gpl_nonfree_version3", not bad, f"forbidden flags present: {bad}")
    lic = {d: b"LGPL version 2.1 or later" in rd("bin/" + d) for d in DLLS}
    r("C4.all_dlls_lgpl_2_1_or_later", all(lic.values()), json.dumps(lic))
    src = {l.split()[0]: l.split()[2] for l in rd("licenses/SOURCES.txt").decode().splitlines() if l.strip()}
    lock = subprocess.run(["git", "-C", a.repo, "show", f"{REV}:engines/media/ffmpeg/deps.lock"], capture_output=True, text=True).stdout
    lockp = {l.split("|")[0]: l.split("|")[3] for l in lock.splitlines() if l and not l.startswith("#")}
    kitp = {}
    if a.kit:
        kitp = {c["name"]: c.get("commit") for c in json.load(open(a.kit))["components"] if c["name"] != "blueberry"}
    ok5 = src == lockp and (not a.kit or kitp == src)
    r("C5.source_pins_consistent", ok5, f"SOURCES.txt {len(src)} == deps.lock {len(lockp)}" + (f" == kit {len(kitp)}" if a.kit else " (kit not given)"))
    names = set()
    try:
        z = zipfile.ZipFile(a.package) if not os.path.isdir(a.package) else None
        names = set(z.namelist()) if z else {os.path.relpath(os.path.join(b, f), a.package).replace(os.sep, "/") for b, _, fs in os.walk(a.package) for f in fs}
    except Exception:
        pass
    need = [f"licenses/{v}" for v in LICS.values()] + ["licenses/toolchain/LICENSE-GCC-RUNTIME-EXCEPTION-3.1.txt", "licenses/toolchain/LICENSE-mingw-w64-winpthreads.txt", "licenses/NOTICE.txt"]
    miss = [n for n in need if n not in names]
    r("C6.licence_texts_shipped", not miss, f"missing: {miss}")

    def grab(prefix):
        out = []
        for f in emb_flags:
            if f.startswith(prefix):
                out += f.split("=", 1)[1].split(",")
        return out
    inv = {"decoders": grab("--enable-decoder="), "encoders": grab("--enable-encoder="), "hwaccels": grab("--enable-hwaccel="),
           "parsers": grab("--enable-parser="), "patent_pool_relevant_decoders": [c for c in grab("--enable-decoder=") if c in ("h264", "hevc", "aac", "aac_latm", "mp3float")],
           "patent_pool_relevant_encoders": [c for c in grab("--enable-encoder=") if c in ("h264_nvenc", "h264_amf", "h264_qsv", "h264_mf", "aac")],
           "note": "hwaccel and *_mf/_nvenc/_amf/_qsv paths call decoders/encoders of the OS or GPU driver; the software decoders h264/hevc/aac/aac_latm/mp3float and the native aac encoder are implemented in avcodec itself. No patent licence is claimed or implied."}
    res["C7.codec_inventory_for_patent_review"] = {"result": "INFO", "detail": inv}
    print("C7 INFO", json.dumps(inv))
    rep = {"schema": "blueberry.ffmpeg_lgpl_check.v1", "package": "runtime.ffmpeg-min@8.1.4-bb.4", "revision": REV, "embedded_configuration": emb, "checks": res,
           "verdict": "PASS" if not fails else "FAIL"}
    if a.out:
        json.dump(rep, open(a.out, "w"), indent=1)
    print("FFMPEG LGPL COPYRIGHT CHECK", rep["verdict"])
    sys.exit(1 if fails else 0)


if __name__ == "__main__":
    main()
