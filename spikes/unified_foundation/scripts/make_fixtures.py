#!/usr/bin/env python3
"""Builds the Phase 01R-E package fixtures: a signed catalogue served by the controlled test HTTP source, test
packages (valid, invalid, hostile), an offline-import folder, and - when --modules is given - the real native module
packages (minimal FFmpeg runtime, media, tinyasr engine, ASR, Persian model pack, Director 3D).

DEVELOPMENT ONLY. Signing keys are generated into <out>/keys (never committed). Signatures are made with the
compiled C tool (bbf_pack, Ed25519 via Monocypher) so the signer and the verifier are the same implementation.
"""
import argparse, hashlib, json, os, shutil, struct, subprocess, sys, zipfile

ap = argparse.ArgumentParser()
ap.add_argument("--out", required=True)
ap.add_argument("--pack", required=True, help="path to bbf_pack(.exe)")
ap.add_argument("--fonts", required=True, help="staged fonts dir")
ap.add_argument("--echo", required=True, help="bbf_echo.dll / .so")
ap.add_argument("--glb", default="", help="PR #6 fixtures/import_ok.glb (3D asset pack)")
ap.add_argument("--modules", default="", help="dir with bbf_media/bbf_asr/bbf_director/director_3d/bb_engine_tinyasr")
ap.add_argument("--ffmpeg-bin", default="", help="minimal FFmpeg bin dir (DLLs)")
ap.add_argument("--model-dir", default="", help="dir with shenava-rizeh-v1.5.tzf + silero_vad.onnx")
ap.add_argument("--platform", default="windows-x64")
a = ap.parse_args()

OUT = os.path.abspath(a.out)
REPO = os.path.join(OUT, "repo"); PK = os.path.join(REPO, "pkgs")
for d in (OUT, REPO, PK, os.path.join(OUT, "keys"), os.path.join(OUT, "evil"), os.path.join(OUT, "offline"), os.path.join(OUT, "repo-old")):
    os.makedirs(d, exist_ok=True)
SO = ".dll" if a.platform.startswith("windows") else ".so"

def sh(*cmd):
    return subprocess.run(cmd, check=True, capture_output=True, text=True).stdout.strip()

KEYS = {}
for kid, name in (("bb-dev-root-1", "dev-root"), ("bb-dev-content-1", "dev-content"), ("bb-untrusted-1", "untrusted")):
    seed = os.path.join(OUT, "keys", name + ".seed")
    pub = sh(a.pack, "keygen", seed) if not os.path.exists(seed) else sh(a.pack, "pub", seed)
    KEYS[name] = (kid, seed, pub)
trust = {"keys": [
    {"key_id": KEYS["dev-root"][0], "pub": KEYS["dev-root"][2], "allow": "native,model,data,asset,placeholder,catalog"},
    {"key_id": KEYS["dev-content"][0], "pub": KEYS["dev-content"][2], "allow": "model,data,asset"}]}
json.dump(trust, open(os.path.join(OUT, "dev-trust.json"), "w"), indent=1)

def sha(p):
    h = hashlib.sha256()
    with open(p, "rb") as f:
        for b in iter(lambda: f.read(1 << 20), b""): h.update(b)
    return h.hexdigest()

def sign(path, key="dev-root"):
    kid, seed, _ = KEYS[key]
    sh(a.pack, "sign", seed, kid, path)

def zip_dir(files, zpath, extra=None):
    """files: list of (arcname, bytes_or_path). extra: list of raw ZipInfo entries for hostile cases"""
    with zipfile.ZipFile(zpath, "w", zipfile.ZIP_DEFLATED) as z:
        for name, src in sorted(files, key=lambda x: x[0]):
            data = src if isinstance(src, bytes) else open(src, "rb").read()
            zi = zipfile.ZipInfo(name, date_time=(2026, 12, 6, 0, 0, 0)); zi.compress_type = zipfile.ZIP_DEFLATED
            zi.external_attr = 0o644 << 16
            z.writestr(zi, data)
        for zi, data in (extra or []):
            z.writestr(zi, data)

CLASS = {"native_module": "native", "asr-runtime": "native", "runtime": "native", "media-component": "native", "director-engine": "native",
         "asr-model": "model", "semantic-model": "model", "3d-asset": "asset", "placeholder": "placeholder"}
CATALOG = []

def package(pid, ver, kind, title, files, deps=(), provides=(), requires=(), entry=None, key="dev-root", platforms=None, core_api=(1, 1),
            source=None, extra_manifest=None, zip_extra=None, inventory_override=None, payload_mode="zip", remote_files=None,
            corrupt_payload=False, mutate_after_sign=False, in_catalog=True, dest=PK, removal=""):
    """files: list of (path_in_package, src). Returns manifest path."""
    base = f"{pid}-{ver}"
    inv = []
    for name, src in files:
        data = src if isinstance(src, bytes) else open(src, "rb").read()
        inv.append({"path": name, "sha256": hashlib.sha256(data).hexdigest(), "bytes": len(data)})
    if inventory_override is not None: inv = inventory_override
    m = {"schema": "blueberry.package/1", "id": pid, "version": ver, "kind": kind,
         "class": CLASS.get(kind, "data"),
         "title": title if isinstance(title, dict) else {"en": title, "fa": title},
         "platforms": platforms or ["any"] if CLASS.get(kind, "data") != "native" else (platforms or [a.platform]),
         "locales": ["fa", "en"], "provides": list(provides), "requires": list(requires),
         "core_api": {"min": core_api[0], "max": core_api[1]},
         "dependencies": [{"id": d, "version": v} for d, v in deps],
         "source": source or {"origin": "phase01r-e fixture", "license": "CC0-1.0 (fixture)"},
         "files": inv,
         "update": {"from": "*", "data_compatible": True, "side_by_side": True},
         "removal": {"impact": removal or f"Removes {pid} {ver}. User projects and media are not touched."},
         "signature": {"alg": "ed25519", "key_id": KEYS[key][0], "file": base + ".manifest.json.sig"}}
    if entry: m["entry"] = {"native": entry}
    if extra_manifest: m.update(extra_manifest)
    installed = sum(f["bytes"] for f in inv)
    if kind == "placeholder":
        m["payload"] = {"type": "none"}
        dl = 0
    elif payload_mode == "zip":
        zp = os.path.join(dest, base + ".zip")
        zip_dir(files, zp, zip_extra)
        zsha = sha(zp) if not corrupt_payload else "0" * 64
        m["payload"] = {"type": "zip", "url": base + ".zip", "sha256": zsha, "bytes": os.path.getsize(zp)}
        dl = os.path.getsize(zp)
    else:
        m["payload"] = {"type": "files", "files": remote_files}
        dl = sum(f["bytes"] for f in remote_files)
    m["sizes"] = {"download_bytes": dl, "installed_bytes": installed}
    mp = os.path.join(dest, base + ".manifest.json")
    open(mp, "w", encoding="utf-8").write(json.dumps(m, ensure_ascii=False, indent=1, sort_keys=True))
    sign(mp, key)
    if mutate_after_sign:           # content changed after signing -> signature must fail
        t = open(mp, encoding="utf-8").read().replace('"version": "' + ver + '"', '"version": "' + ver + '" ', 1)
        open(mp, "w", encoding="utf-8").write(t)
    if in_catalog:
        CATALOG.append({"id": pid, "version": ver, "kind": kind, "title": m["title"], "platforms": m["platforms"],
                        "provides": m["provides"], "dependencies": m["dependencies"], "download_bytes": dl,
                        "installed_bytes": installed, "manifest": "pkgs/" + base + ".manifest.json", "manifest_sha256": sha(mp)})
    return mp

F = a.fonts
font_files = [("Vazirmatn-Regular.ttf", os.path.join(F, "Vazirmatn-Regular.ttf")), ("Vazirmatn-Bold.ttf", os.path.join(F, "Vazirmatn-Bold.ttf"))]
package("font.vazirmatn", "33.3.0", "font", {"en": "Vazirmatn font", "fa": "قلم وزیرمتن"}, font_files, provides=["font.family.vazirmatn@1"], key="dev-content",
        source={"origin": "https://github.com/rastikerdar/vazirmatn/releases/tag/v33.003", "license": "OFL-1.1"})

def template(tid, ver, title, renderer="subtitle.static@1", style=None):
    t = {"schema": "blueberry.subtitle-template/1", "id": tid, "version": ver, "title": title,
         "renderer": {"requires": renderer, "min_features": ["word_timing"]},
         "fonts": [{"package": "font.vazirmatn", "version": "^33.0.0", "family": "Vazirmatn"}],
         "preview": {"aspect": "9:16", "sample_text_fa": "سلام! این یک پیش‌نمایش است", "duration_ms": 3000},
         "static_style": style or {"font": "Vazirmatn", "size": 72, "bold": True, "primary": "#FFFFFF", "highlight": "#FFD700",
                                   "outline": 4, "outline_color": "#000000", "alignment": 2, "margin_v": 220, "max_words": 4, "max_ms": 2500, "anim": "highlight"}}
    return [("template.json", json.dumps(t, ensure_ascii=False, indent=1).encode()), ("preview.txt", ("preview of " + tid + " " + ver + "\n").encode())]

package("template.fa.bold-pop", "1.0.0", "subtitle-template", {"en": "Bold pop (fixture)", "fa": "درشت پاپ (نمونه)"}, template("template.fa.bold-pop", "1.0.0", {"en": "Bold pop", "fa": "درشت پاپ"}),
        deps=[("font.vazirmatn", "^33.0.0")], requires=["subtitle.static@1"], key="dev-content")
package("template.fa.bold-pop", "1.1.0", "subtitle-template", {"en": "Bold pop (fixture)", "fa": "درشت پاپ (نمونه)"}, template("template.fa.bold-pop", "1.1.0", {"en": "Bold pop v1.1", "fa": "درشت پاپ ۱٫۱"},
        style={"font": "Vazirmatn", "size": 80, "bold": True, "primary": "#FFFFFF", "highlight": "#00E5FF", "outline": 5, "alignment": 2, "margin_v": 240, "max_words": 3, "max_ms": 2000, "anim": "highlight"}),
        deps=[("font.vazirmatn", "^33.0.0")], requires=["subtitle.static@1"], key="dev-content")
package("template.fa.karaoke-adv", "1.0.0", "subtitle-template", {"en": "Karaoke (needs advanced renderer)", "fa": "کارائوکه (نیازمند رندرگر پیشرفته)"},
        template("template.fa.karaoke-adv", "1.0.0", {"en": "Karaoke", "fa": "کارائوکه"}, renderer="subtitle.advanced@1"), deps=[("font.vazirmatn", "^33.0.0")], key="dev-content")
package("module.echo", "1.0.0", "native_module", "Echo test module", [("bbf_echo" + SO, a.echo)], provides=["echo@1"], entry="bbf_echo" + SO)
if a.glb:
    package("asset.director.demo-props", "1.0.0", "3d-asset", {"en": "Director demo props", "fa": "اشیای نمونهٔ کارگردان"}, [("props/import_ok.glb", a.glb)],
            provides=["director.assets.demo@1"], key="dev-content", source={"origin": "PR #6 @ 1bb1044 fixtures/import_ok.glb", "license": "fixture"})
# future modules: capability declarations only
for pid, prov, title in (("placeholder.subtitle-intelligence", "subtitle.intelligence@1", "Advanced Subtitle Intelligence"),
                         ("placeholder.template-marketplace", "template.marketplace@1", "Template Marketplace"),
                         ("placeholder.asr-en", "asr.language.en@1", "English ASR language pack"),
                         ("placeholder.visual-model", "vision.model@1", "Optional visual model"),
                         ("placeholder.ai-provider", "ai.provider@1", "AI provider adapter"),
                         ("placeholder.instagram", "social.instagram@1", "Instagram client integration"),
                         ("placeholder.video-editor", "editor.timeline@1", "Future video editor"),
                         ("placeholder.social-next", "social.platform@1", "Future social platforms")):
    package(pid, "0.0.1", "placeholder", title, [], provides=[prov])
# dependency graph cases
package("test.cycle-a", "1.0.0", "font", "cycle a", [("a.txt", b"a")], deps=[("test.cycle-b", "*")], key="dev-content")
package("test.cycle-b", "1.0.0", "font", "cycle b", [("b.txt", b"b")], deps=[("test.cycle-a", "*")], key="dev-content")
package("test.needs-missing", "1.0.0", "font", "missing dep", [("m.txt", b"m")], deps=[("test.ghost", "^1.0.0")], key="dev-content")
package("test.needs-newer", "1.0.0", "font", "incompatible dep", [("n.txt", b"n")], deps=[("font.vazirmatn", ">=40.0.0")], key="dev-content")
# invalid packages (each must be rejected, none may become active)
package("test.bad-sig", "1.0.0", "font", "tampered manifest", [("x.txt", b"x")], key="dev-content", mutate_after_sign=True)
package("test.untrusted", "1.0.0", "font", "unknown signer", [("x.txt", b"x")], key="untrusted")
package("test.content-native", "1.0.0", "native_module", "native signed by content key", [("bbf_echo" + SO, a.echo)], entry="bbf_echo" + SO, key="dev-content")
package("test.bad-payload", "1.0.0", "font", "payload checksum mismatch", [("x.txt", b"x")], key="dev-content", corrupt_payload=True)
package("test.core-api", "1.0.0", "font", "needs core API 99", [("x.txt", b"x")], key="dev-content", core_api=(99, 99))
package("test.wrong-os", "1.0.0", "native_module", "macOS only", [("bbf_echo" + SO, a.echo)], entry="bbf_echo" + SO, platforms=["macos-arm64"])
package("test.exe-in-data", "1.0.0", "subtitle-template", "data with exe", [("template.json", b"{}"), ("tool.exe", b"MZ\x90\x00")], key="dev-content")
package("test.entry-in-data", "1.0.0", "subtitle-template", "data with entry", [("template.json", b"{}")], key="dev-content", extra_manifest={"entry": {"native": "template.json"}})
package("test.extra-file", "1.0.0", "font", "unlisted file", [("x.txt", b"x")], key="dev-content", zip_extra=[(zipfile.ZipInfo("hidden.dat"), b"not in inventory")])
# hostile archives: inventory is clean, the zip itself carries the attack
def hostile(pid, zi_name, data=b"evil", attr=None, comp=zipfile.ZIP_DEFLATED):
    zi = zipfile.ZipInfo(zi_name); zi.compress_type = comp
    if attr is not None: zi.external_attr = attr
    package(pid, "1.0.0", "font", pid, [("ok.txt", b"ok")], key="dev-content", zip_extra=[(zi, data)])
hostile("test.zip-traversal", "../../escape.txt")
hostile("test.zip-absolute", "/tmp/abs.txt")
hostile("test.zip-drive", "C:/Windows/evil.txt")
hostile("test.zip-symlink", "link", b"../../../etc", attr=(0o120777 << 16))
hostile("test.zip-dupcase", "OK.TXT")
hostile("test.zip-bomb", "zeros.bin", b"\0" * (300 << 20))
hostile("test.zip-reserved", "con.txt")
hostile("test.zip-ads", "ok.txt:stream")
hostile("test.zip-exe-sig", "image.png", b"MZ\x90\x00\x03\x00\x00\x00" + b"\0" * 64)

# real native packages
def files_in(d, pattern_ext):
    return sorted([(n, os.path.join(d, n)) for n in os.listdir(d) if n.lower().endswith(pattern_ext)])
if a.modules:
    M = a.modules
    if a.ffmpeg_bin and os.path.isdir(a.ffmpeg_bin):
        ff = files_in(a.ffmpeg_bin, ".dll" if SO == ".dll" else ".so")
        lic = os.path.join(os.path.dirname(a.ffmpeg_bin.rstrip("/\\")), "share", "blueberry")
        extra = [("licenses/" + n, os.path.join(lic, n)) for n in (os.listdir(lic) if os.path.isdir(lic) else []) if os.path.isfile(os.path.join(lic, n))]
        package("runtime.ffmpeg-min", "8.1.4-bb1", "runtime", {"en": "Minimal FFmpeg runtime (LGPL)", "fa": "اجرای حداقلی FFmpeg"}, ff + extra,
                provides=["runtime.ffmpeg@8"], source={"origin": "PR #4 @ 0aa0039 ffmpeg/build_ffmpeg.sh (FFmpeg n8.1.4 b591b1f, pinned deps.lock)", "license": "LGPL-2.1-or-later"},
                removal="Media, transcription of video files and export stop working until reinstalled. Projects and media are kept.")
    if os.path.exists(os.path.join(M, "bbf_media" + SO)):
        package("module.media", "0.1.0", "native_module", {"en": "Media", "fa": "رسانه"}, [("bbf_media" + SO, os.path.join(M, "bbf_media" + SO))],
                deps=[("runtime.ffmpeg-min", "^8.1.4-bb1")], provides=["media@1"], requires=["runtime.ffmpeg@8"], entry="bbf_media" + SO,
                extra_manifest={"native_search_dirs": ["runtime.ffmpeg-min"]})
    if os.path.exists(os.path.join(M, "bb_engine_tinyasr" + SO)):
        package("engine.tinyasr", "0.1.0-70dc778", "asr-runtime", {"en": "tinyasr engine", "fa": "موتور tinyasr"}, [("bb_engine_tinyasr" + SO, os.path.join(M, "bb_engine_tinyasr" + SO))],
                provides=["asr.engine.tinyasr@1"], source={"origin": "https://github.com/dkaraush/tinyasr @ 70dc7786290e6481693242ab9f296b6e446576e1 + PR #7 plugin", "license": "GPL-3.0-or-later"})
    if os.path.exists(os.path.join(M, "bbf_asr" + SO)):
        package("module.asr", "0.1.0", "native_module", {"en": "Transcription", "fa": "رونویسی"}, [("bbf_asr" + SO, os.path.join(M, "bbf_asr" + SO))],
                deps=[("engine.tinyasr", "*"), ("module.media", "^0.1.0")], provides=["asr@1"], requires=["media@1"], entry="bbf_asr" + SO)
    if os.path.exists(os.path.join(M, "bbf_director" + SO)):
        dd = "director_3d" + SO if SO == ".dll" else "libdirector_3d.so"
        package("module.director3d", "0.1.0", "native_module", {"en": "Director 3D", "fa": "کارگردان سه‌بعدی"},
                [("bbf_director" + SO, os.path.join(M, "bbf_director" + SO)), (dd, os.path.join(M, dd))],
                provides=["director.scene@1"], entry="bbf_director" + SO, source={"origin": "PR #6 @ 1bb1044 (engine unchanged) + Phase 01R-E adapter", "license": "project"})
if a.model_dir and os.path.isdir(a.model_dir):
    mf = [("shenava-rizeh-v1.5.tzf", os.path.join(a.model_dir, "shenava-rizeh-v1.5.tzf")), ("silero_vad.onnx", os.path.join(a.model_dir, "silero_vad.onnx"))]
    for n, p in mf: shutil.copy(p, os.path.join(PK, "blob-" + n))
    remote = [{"path": n, "url": "blob-" + n, "sha256": sha(p), "bytes": os.path.getsize(p)} for n, p in mf]
    asr_pack = {"package_id": "asr.fa.shenava-rizeh-v1.5", "version": "1.5.0", "engine": "tinyasr", "engine_abi": 1, "language": ["fa"],
                "license": "GPL-3.0-or-later", "engine_config": {"model": "Shenava Rizeh v1.5", "asr": "shenava-rizeh-v1.5.tzf", "vad": "silero_vad.onnx", "language": "fa"}}
    package("asr.fa.shenava-rizeh-v1.5", "1.5.0", "asr-model", {"en": "Persian ASR - Shenava Rizeh v1.5", "fa": "مدل گفتار فارسی شنوا ریزه ۱٫۵"}, mf,
            deps=[("engine.tinyasr", "*")], provides=["asr.model.fa@1"], payload_mode="files", remote_files=remote,
            source={"origin": "https://huggingface.co/Reza2kn/Shenava-Rizeh-v1.5 @ 1ffa079afe0f093ce9074f1a5cebf8b7101d9813", "license": "GPL-3.0-or-later"},
            extra_manifest={"asr_pack": asr_pack})

def write_catalog(path, serial, entries):
    c = {"schema": "blueberry.catalog/1", "serial": serial, "generated_by": "make_fixtures.py (phase01r-e)", "packages": entries}
    open(path, "w", encoding="utf-8").write(json.dumps(c, ensure_ascii=False, indent=1))
    sign(path)
write_catalog(os.path.join(REPO, "catalog.json"), 2, CATALOG)
# an older, validly signed catalogue: must be refused once serial 2 was seen (rollback / replay protection)
shutil.copytree(PK, os.path.join(OUT, "repo-old", "pkgs"), dirs_exist_ok=True)
write_catalog(os.path.join(OUT, "repo-old", "catalog.json"), 1, [e for e in CATALOG if e["id"] == "font.vazirmatn"])
# offline import folder (USB stick scenario): manifest + signature + payload, no catalogue, no network
for f in ("template.fa.bold-pop-1.0.0", "font.vazirmatn-33.3.0"):
    for ext in (".manifest.json", ".manifest.json.sig", ".zip"):
        shutil.copy(os.path.join(PK, f + ext), os.path.join(OUT, "offline", f + ext))
summary = {"packages": len(CATALOG), "ids": sorted({e["id"] for e in CATALOG}), "trust": [k["key_id"] for k in trust["keys"]]}
json.dump(summary, open(os.path.join(OUT, "fixtures_summary.json"), "w"), indent=1)
print(json.dumps(summary))
