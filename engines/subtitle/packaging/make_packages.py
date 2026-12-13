#!/usr/bin/env python3
"""Engineering packages for the subtitle@1 module (I-SUBTITLE, PH06-I01). NOT a release; production signing and
FriBidi redistribution are NOT approved (see docs/development/phase06/agents/I-SUBTITLE/DEPENDENCY_LICENSE_INVENTORY.md).

    python make_packages.py --dll bb_subtitle.dll --fonts <fetch_fonts.sh out> --licenses <textdeps>/share/licenses
                            --sources <textdeps>/share/blueberry/SOURCES.txt --out <dir> [--source-sha SHA]
                            [--stage-store <packages-root>]

Writes <out>/import/ — an offline-import folder in the package-manifest.v1 format (src/packages/pkg_manifest.c):
  bb.subtitle-1.1.0      kind native_module (class native), platforms [windows-x64], entry bb_subtitle.dll
  font.base-1.0.0        kind font          (class data),   fonts/*.ttf + OFL texts
  bb.tpl.core-1.0.0      kind template-pack (class data),   templates/<id>/<version>/template.json
Versions are immutable per package (PH06-I02): bb.subtitle moved to 1.0.1 (F1-F8), 1.0.2 (F2-R1) and 1.1.0 (PH06-IJ-ADOPT01: native 1.5.0 asset services, private Rules semantic, F7-R1, O1) because its executable bytes changed; the data
packages keep 1.0.0 because their contents are byte-identical (their archives reproduce the PH06-I01 hashes).
each as <id>-<ver>.zip + <id>-<ver>.manifest.json + .manifest.json.sig, signed with a FIXTURE key ("test-*", fixed
public seed, ed25519_ref.py) accepted only by bb_packages_testtrust. Also writes <out>/test_key.json (key id + public
key), <out>/packages.json (sizes, SHA-256) and <out>/SHA256SUMS.txt. --stage-store lays the same payloads out as the
package manager's store (<root>/store/<id>/<ver>/payload/...) for the pre-package harness run.

Deterministic: sorted entries, fixed ZIP timestamps, LF JSON, so identical inputs give identical archives."""
import argparse
import hashlib
import json
import os
import pathlib
import shutil
import sys
import zipfile

HERE = pathlib.Path(__file__).resolve().parent
ENGINE = HERE.parent
sys.path.insert(0, str(HERE))
import ed25519_ref  # noqa: E402

KEY_ID = "test-bb-subtitle-ci"
KEY_SEED = hashlib.sha256(b"blueberry PH06-I01 subtitle engineering fixture key (public seed, test only)").digest()
DOMAIN = b"blueberry.package-manifest.v1"
ZIP_DATE = (2026, 1, 1, 0, 0, 0)
VERSIONS = {"bb.subtitle": "1.1.0", "font.base": "1.0.0", "bb.tpl.core": "1.0.0"}


def sha(b):
    return hashlib.sha256(b).hexdigest()


def make_zip(path, files):
    with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        for name in sorted(files):
            zi = zipfile.ZipInfo(name, ZIP_DATE)
            zi.compress_type = zipfile.ZIP_DEFLATED
            zi.external_attr = 0o644 << 16
            z.writestr(zi, files[name])


def package(out, pid, kind, cls, files, extra, source_sha):
    VERSION = VERSIONS[pid]
    zp = out / f"{pid}-{VERSION}.zip"
    make_zip(zp, files)
    zb = zp.read_bytes()
    man = {"schema": 1, "id": pid, "version": VERSION, "kind": kind, "signing_class": cls}
    man.update(extra)
    man["core_api"] = {"min": 1, "max": 1}
    man["archive"] = {"url": zp.name, "sha256": sha(zb), "bytes": len(zb), "unpacked_bytes": sum(len(v) for v in files.values())}
    man["files"] = [{"path": n, "sha256": sha(files[n]), "bytes": len(files[n])} for n in sorted(files)]
    man["source"] = "https://github.com/hassan-anari/Blueberry"
    man["provenance"] = {"builder": "engines/subtitle/packaging/make_packages.py", "source_sha": source_sha,
                         "engineering_build": True, "signing": "test fixture key (not a release signature)"}
    mb = json.dumps(man, ensure_ascii=False, indent=1).encode("utf-8") + b"\n"
    mp = out / f"{pid}-{VERSION}.manifest.json"
    mp.write_bytes(mb)
    sig = ed25519_ref.sign(KEY_SEED, DOMAIN + b"\n" + mb)
    assert ed25519_ref.verify(ed25519_ref.public_key(KEY_SEED), DOMAIN + b"\n" + mb, sig)
    (out / (mp.name + ".sig")).write_text(json.dumps({"alg": "ed25519", "key_id": KEY_ID, "sig": sig.hex()}), encoding="utf-8")
    return {"id": pid, "version": VERSION, "kind": kind, "class": cls, "files": len(files),
            "unpacked_bytes": man["archive"]["unpacked_bytes"], "archive": zp.name, "archive_bytes": len(zb),
            "archive_sha256": man["archive"]["sha256"], "manifest_sha256": sha(mb)}


NOTICE = """Blueberry subtitle@1 module (bb.subtitle {ver}) - ENGINEERING BUILD, NOT A RELEASE.
Source: https://github.com/hassan-anari/Blueberry @ {sha}

bb_subtitle.dll statically links the following third-party libraries (exact pins: SOURCES.txt):
  FreeType 2.14.3      FreeType License (FTL)          licenses/freetype-FTL.txt, freetype-LICENSE.txt
  HarfBuzz 11.5.1      MIT ("Old MIT")                 licenses/harfbuzz-COPYING.txt
  GNU FriBidi 1.0.16   LGPL-2.1-or-later               licenses/fribidi-COPYING-LGPL-2.1.txt
  zlib 1.3.1           Zlib                            licenses/zlib.txt
  cJSON 1.7.18         MIT                             licenses/cJSON-LICENSE.txt
  MinGW-w64 GCC runtime (libgcc, libstdc++, winpthreads) linked statically under the GCC Runtime Library Exception.

LGPL NOTICE (FriBidi): this engineering build links FriBidi statically. Static linking of an LGPL library into a
distributed binary requires that recipients can relink the module with a modified FriBidi (LGPL-2.1 section 6).
Production redistribution of this build is NOT approved. The compliant alternatives (FriBidi as a separate,
replaceable DLL, or shipping relinkable object files of bb_subtitle) are documented in DEPENDENCY_LICENSE_INVENTORY.md.
FriBidi corresponding source: https://github.com/fribidi/fribidi/tree/68162babff4f39c4e2dc164a5e825af93bda9983
"""


def engine_manifest_bytes(a):
    raw = (ENGINE / "engine_manifest.json").read_bytes()
    if not a.engine_version:
        return raw   # the accepted manifest, byte for byte
    m = json.loads(raw)
    m["version"] = a.engine_version
    for p in m["provides"]:
        if p["id"] == "subtitle@1" and "semantic_model" not in p["features"]:
            p["features"].append("semantic_model")
    if not any(o["package_id"] == a.semantic_runtime_id for o in m.get("optional_packages", [])):
        m.setdefault("optional_packages", []).append({"package_id": a.semantic_runtime_id, "purpose": "runtime"})
    if "semantic-model" not in m.setdefault("consumes", []):
        m["consumes"].append("semantic-model")
    return (json.dumps(m, indent=1, ensure_ascii=False) + "\n").encode("utf-8")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--dll", required=True)
    ap.add_argument("--fonts", required=True)
    ap.add_argument("--licenses", required=True)
    ap.add_argument("--sources", required=True)
    ap.add_argument("--cjson-license")
    ap.add_argument("--out", required=True)
    ap.add_argument("--source-sha", default="unknown")
    ap.add_argument("--data-source-sha", help="provenance of the unchanged data packages (the revision that first produced "
                    "these immutable versions); default --source-sha. With it, an unchanged font.base / bb.tpl.core version "
                    "reproduces its original manifest and signature byte for byte (PH06-I02)")
    ap.add_argument("--stage-store")
    ap.add_argument("--platform", default="windows-x64", help="native platform tag (CI: windows-x64; a Linux dev check may pass its own tag)")
    # PH06-SEM-ACT03 (Option A engineering variant only): the DLL built with -DBBS_SEMANTIC_MODEL. The signed engine
    # manifest gets the existing subtitle@1 feature semantic_model, the runtime package as optional "runtime" package and
    # the "semantic-model" consumes kind; the engine version must be a NEW immutable version (never 1.1.0).
    ap.add_argument("--engine-version", help="engine package version of an FP32 variant (e.g. 1.2.0-eng.1); must differ from 1.1.0")
    ap.add_argument("--semantic-runtime-id", help="runtime package id the FP32 variant declares (e.g. runtime.semantic-ort)")
    a = ap.parse_args()
    if bool(a.engine_version) != bool(a.semantic_runtime_id):
        sys.exit("--engine-version and --semantic-runtime-id go together (FP32 variant)")
    if a.engine_version:
        if a.engine_version == VERSIONS["bb.subtitle"]:
            sys.exit(f"an FP32 variant must not reuse the accepted engine version {a.engine_version} (immutable versions)")
        VERSIONS["bb.subtitle"] = a.engine_version
    ed25519_ref.selftest()
    out = pathlib.Path(a.out)
    imp = out / "import"
    if imp.exists():
        shutil.rmtree(imp)
    imp.mkdir(parents=True)

    lic = pathlib.Path(a.licenses)
    native = {"bb_subtitle.dll": pathlib.Path(a.dll).read_bytes(),
              # PH06-IJ-ADOPT01: the 1.5.0 package manager reads the signed engine manifest from "engine.manifest.json"
              # at the payload root (src/packages/pkg_engine.c, N-12); the source file keeps its name
              "engine.manifest.json": engine_manifest_bytes(a),
              "THIRD_PARTY_NOTICES.txt": NOTICE.format(sha=a.source_sha, ver=VERSIONS["bb.subtitle"]).encode("utf-8"),
              "SOURCES.txt": pathlib.Path(a.sources).read_bytes()}
    for f in sorted(lic.iterdir()):
        native["licenses/" + f.name] = f.read_bytes()
    if a.cjson_license:
        native["licenses/cJSON-LICENSE.txt"] = pathlib.Path(a.cjson_license).read_bytes()

    fonts = {}
    fd = pathlib.Path(a.fonts)
    for f in sorted(fd.iterdir()):
        if f.suffix.lower() in (".ttf", ".otf") or f.name.endswith("-OFL.txt"):
            fonts["fonts/" + f.name] = f.read_bytes()

    tpls = {}
    td = ENGINE / "templates" / "core"
    for f in sorted(td.rglob("template.json")):
        tpls["templates/" + f.relative_to(td).as_posix()] = f.read_bytes()

    caps = json.loads(native["engine.manifest.json"])["provides"]
    res = [
        package(imp, "bb.subtitle", "native_module", "native", native,
                {"title": "Blueberry subtitle engine (engineering)", "license": "LicenseRef-Blueberry-pending",
                 "platforms": [a.platform], "module_abi": 1, "entry": "bb_subtitle.dll",
                 "capabilities": [c["id"] for c in caps], "locales": ["fa", "en"]}, a.source_sha),
        package(imp, "font.base", "font", "data", fonts,
                {"title": "Base fonts (Vazirmatn, Inter, Noto Emoji)", "license": "OFL-1.1", "platforms": ["any"],
                 "locales": ["fa", "en"]}, a.data_source_sha or a.source_sha),
        package(imp, "bb.tpl.core", "template-pack", "data", tpls,
                {"title": "Core subtitle templates (declarative data)", "license": "LicenseRef-Blueberry-pending",
                 "platforms": ["any"], "locales": ["any"]}, a.data_source_sha or a.source_sha),
    ]
    (out / "test_key.json").write_text(json.dumps({"key_id": KEY_ID, "public_key": ed25519_ref.public_key(KEY_SEED).hex(),
                                                   "allow": "native,data", "note": "fixed public seed; test-* key; "
                                                   "accepted only by bb_packages_testtrust"}, indent=1), encoding="utf-8")
    (out / "packages.json").write_text(json.dumps({"source_sha": a.source_sha, "packages": res}, indent=1), encoding="utf-8")
    with open(out / "SHA256SUMS.txt", "w", encoding="utf-8", newline="\n") as s:
        for f in sorted(imp.iterdir()):
            s.write(f"{sha(f.read_bytes())}  import/{f.name}\n")
    if a.stage_store:
        root = pathlib.Path(a.stage_store) / "store"
        for pid, files in (("bb.subtitle", native), ("font.base", fonts), ("bb.tpl.core", tpls)):
            for n, b in files.items():
                p = root / pid / VERSIONS[pid] / "payload" / n
                p.parent.mkdir(parents=True, exist_ok=True)
                p.write_bytes(b)
    for r in res:
        print(f"{r['id']}-{r['version']}: {r['files']} files, {r['unpacked_bytes']} B unpacked, {r['archive_bytes']} B zip, sha256 {r['archive_sha256']}")


if __name__ == "__main__":
    main()
