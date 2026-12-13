#!/usr/bin/env python3
"""PRV-R09 — generate the model preparation recipes and the embedded preparation sources (offline, deterministic).

    gen_prep_recipes.py            write packaging/prep/prep-recipes.v1.json and src/prep/prep_embedded.c
    gen_prep_recipes.py --check    regenerate in memory; exit 1 when a committed output is stale (CI)
    gen_prep_recipes.py --fixture OUT_DIR --base-url URL
                                   write a FIXTURE recipe set (fixture "upstream" files, fixture issued manifests signed
                                   with a public-seed fixture key, fixture runtime/toolchain archives) for CI tests only

Inputs (all committed, never weights):
  engines/asr/packaging/models.lock.json + make_packages.py   accepted ASR packs, upstream URLs, pins, issued identities
  integrations/media_asr/issued/*.manifest.json(.sig)          committed issued signed manifests
  engines/semantic/model/PIN.txt, packaging/build_local_model_package.py   pinned Semantic snapshot + local procedure
  packaging/prep/semantic-toolchain.lock.json                  pinned CPython runtime + conversion wheels (hashes, sizes)

Nothing here downloads or substitutes anything; every URL in the output is copied from a committed pin.
"""
import argparse, base64, hashlib, io, json, os, sys, zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
OUT_JSON = os.path.join(ROOT, "packaging", "prep", "prep-recipes.v1.json")
OUT_C = os.path.join(ROOT, "src", "prep", "prep_embedded.c")
TOOLCHAIN = os.path.join(ROOT, "packaging", "prep", "semantic-toolchain.lock.json")
MIB = 1 << 20

# sources the service writes into its private work tree before running a step (repo-relative layout is kept, so the
# unchanged scripts find each other exactly as in a checkout)
ASR_SOURCES = ["tools/prep/prepare_asr_model.py", "engines/asr/packaging/make_packages.py",
               "engines/asr/packaging/models.lock.json", "engines/asr/packaging/ed25519_ref.py"]
SEM_SOURCES = ["engines/semantic/packaging/build_local_model_package.py", "engines/semantic/packaging/make_packages.py",
               "engines/semantic/packaging/ed25519_ref.py", "engines/semantic/model/reference.py",
               "engines/semantic/model/PIN.txt", "engines/semantic/eval/semantic_eval_fa.jsonl"]
SEM_LICENSE = {"name": "LICENSE", "sha256": "cfc7749b96f63bd31c3c42b5c471bf756814053e847c10f3eb003417bc523d30", "bytes": 11358}


def sha(b):
    return hashlib.sha256(b).hexdigest()


def read(rel):
    return open(os.path.join(ROOT, rel), "rb").read()


def asr_recipes(sources, runtime):
    sys.path.insert(0, os.path.join(ROOT, "engines", "asr", "packaging"))
    import make_packages as mp  # noqa: E402
    out = []
    for pk in mp.LOCK["packs"]:
        pid, ver = pk["package_id"], pk["package_version"]
        base = f"integrations/media_asr/issued/{pid}-{ver}.manifest.json"
        mb, sb = read(base), read(base + ".sig")
        assert sha(mb) == mp.MODEL_ISSUED_MANIFEST_SHA256[f"{pid}@{ver}"], pid
        m = json.loads(mb)
        inv = {f["path"]: f for f in m["files"]}
        for f in pk["files"]:
            assert inv[f["name"]]["sha256"] == f["sha256"] and inv[f["name"]]["bytes"] == f["bytes"], (pid, f["name"])
        for rel in (base, base + ".sig"):
            sources.setdefault(rel, read(rel))
        dl = sum(f["bytes"] for f in pk["files"])
        arch, inst = m["archive"]["bytes"], m["archive"]["unpacked_bytes"]
        out.append({
            "id": pid, "version": ver, "kind": m["kind"], "consumer": "asr", "role": pk["role"], "title": pk["model"],
            "languages": pk["languages"], "license_declared": pk["license_declared"],
            "redistribution": "not authorised (G11): pinned upstream files are downloaded on this device and the package is "
                              "constructed locally; nothing is uploaded or published",
            "identity": {"manifest_sha256": sha(mb), "archive_sha256": m["archive"]["sha256"], "archive_bytes": arch,
                         "installed_bytes": inst, "manifest": base, "signature": base + ".sig",
                         "signer_key_id": json.loads(sb)["key_id"]},
            "requires": m.get("dependencies", []), "needs_for_use": [],
            "downloads": [{"name": f["name"], "url": f["url"], "sha256": f["sha256"], "bytes": f["bytes"],
                           "dest": f"cache/{pid}/{f['name']}"} for f in pk["files"]],
            "runtime": runtime["id"], "toolchain": None,
            "sources": ASR_SOURCES + [base, base + ".sig"],
            "steps": [{"script": "tools/prep/prepare_asr_model.py",
                       "args": ["--cache", "{work}/cache", "--out", "{out}", "--package", f"{pid}@{ver}"]}],
            "output": {"manifest": f"{pid}-{ver}.manifest.json", "verify": "manifest_sha256"},
            "download_bytes": dl,
            # downloaded files + archive written by the step + staged import copy + installed payload, plus 64 MiB margin
            "disk_peak_bytes": dl + arch + arch + inst + 64 * MIB,
            "memory_note": "the step holds the payload and the archive in memory (about 2x the archive size)",
        })
    return out


def semantic_recipe(sources, runtime, tc):
    pin = {}
    for line in read("engines/semantic/model/PIN.txt").decode().splitlines():
        p = line.split()
        if p and p[0] in ("repo", "revision"):
            pin[p[0]] = p[1]
        if p and p[0] == "sha256":
            pin.setdefault("files", []).append({"name": p[1], "sha256": p[2], "bytes": int(p[3])})
    files = pin["files"] + [SEM_LICENSE]
    dl = [{"name": f["name"], "url": f"https://huggingface.co/{pin['repo']}/resolve/{pin['revision']}/{f['name']}",
           "sha256": f["sha256"], "bytes": f["bytes"], "dest": f"work/hf/{f['name']}"} for f in files]
    blp = read("engines/semantic/packaging/build_local_model_package.py").decode()
    fp32 = blp.split('PIN_FP32 = "')[1].split('"')[0]
    vocab = blp.split('PIN_VOCAB = "')[1].split('"')[0]
    pkid, pkver = blp.split('PKG_ID, PKG_VER = "')[1].split('"')[0], blp.split('PKG_ID, PKG_VER = "')[1].split('"')[2]
    tc_dl = sum(w["bytes"] for w in tc["wheels"])
    tc_un = sum(w["unpacked_bytes"] for w in tc["wheels"])
    snap = sum(f["bytes"] for f in files)
    onnx_est, inst_est, arch_est = 650 * 1000 * 1000, 650474106, 600570165   # FP32_INSTALL_HANDOFF.md section 1
    return {
        "id": pkid, "version": pkver, "kind": "semantic-model", "consumer": "semantic", "role": "optional",
        "title": "ShenavaSanj FP32 (Persian semantic emphasis)", "languages": ["fa"],
        "license_declared": "Apache-2.0 (upstream LICENSE at the pinned revision, packaged)",
        "redistribution": "not authorised (G11): the pinned upstream snapshot is downloaded and converted on this device; "
                          "nothing is uploaded or published",
        "identity": {"content_pins": {"shenavasanj_fp32.onnx": fp32, "vocab.txt": vocab},
                     "signer_key_id": "test-j-semantic-model", "manifest_sha256": None,
                     "note": "manifest/archive digests vary with the local DEFLATE build; the product pins the content "
                             "(src/ui/bb_semantic_opt.c PINS, engines/semantic/src/bbsem_pins.h)"},
        "requires": [],
        "needs_for_use": [{"id": "runtime.semantic-ort", "version": "1.32.0-bb.2"}, {"id": "bb.subtitle", "version": "1.2.0-eng.1"}],
        "needs_for_use_note": "the model package has no package dependency and can be prepared first; FP32 use also needs the "
                              "runtime and engine packages, which come from the shared package catalogue (R03), not from this service",
        "downloads": dl, "runtime": runtime["id"], "toolchain": tc["id"],
        "sources": SEM_SOURCES,
        "steps": [{"script": "engines/semantic/packaging/build_local_model_package.py",
                   "args": ["--work", "{work}/work", "--out", "{out}", "--skip-download"]}],
        "output": {"manifest": f"{pkid}-{pkver}.manifest.json", "verify": "content_pins"},
        "download_bytes": snap + tc_dl + runtime["bytes"],
        "toolchain_download_bytes": tc_dl, "toolchain_installed_bytes": tc_un,
        # toolchain + runtime + snapshot + exported ONNX + package archive + staged import copy + installed payload
        "disk_peak_bytes": tc_un + 40 * 1000 * 1000 + snap + onnx_est + arch_est + arch_est + inst_est + 256 * MIB,
        "memory_note": "conversion and packaging load the full FP32 model (several GB of memory while preparing)",
        # D02 B: deepest path the conversion creates under its job folder ({work}/work/..., out/) for the Windows path
        # preflight; an estimate until the owner-run preparation records the real tree
        "work_path_chars": 96,
    }


def build(tc):
    sources = {}
    runtime = dict(tc["runtime"])
    recipes = asr_recipes(sources, runtime) + [semantic_recipe(sources, runtime, tc)]
    for r in recipes:
        for rel in r["sources"]:
            sources.setdefault(rel, read(rel))
    doc = {"schema": "blueberry.prep_recipes.v1",
           "note": "PRV-R09 generated by tools/prep/gen_prep_recipes.py; do not edit. Engineering TEST trust only.",
           "runtimes": {runtime["id"]: runtime},
           "toolchains": {tc["id"]: {"runtime": runtime["id"], "wheels": tc["wheels"],
                                     "download_bytes": sum(w["bytes"] for w in tc["wheels"]),
                                     "unpacked_bytes": sum(w["unpacked_bytes"] for w in tc["wheels"]),
                                     # D02 B: longest wheel member path (Windows path preflight); C: Microsoft runtime
                                     "max_path_chars": max(w["max_path_chars"] for w in tc["wheels"]),
                                     "system_requirements": tc.get("system_requirements", [])}},
           "sources": {rel: {"sha256": sha(b), "bytes": len(b)} for rel, b in sorted(sources.items())},
           "recipes": recipes}
    js = (json.dumps(doc, indent=1, ensure_ascii=False) + "\n").encode()
    return js, sources


def c_source(js, sources):
    out = ["/* GENERATED by tools/prep/gen_prep_recipes.py (PRV-R09). Do not edit; CI runs --check.",
           " * The preparation recipes and the unchanged repository sources the preparation steps run. No weights. */",
           '#include "prep_internal.h"', ""]

    def arr(name, b):
        out.append(f"static const unsigned char {name}[{len(b) + 1}] = {{")
        for i in range(0, len(b), 24):
            out.append("    " + ",".join(str(x) for x in b[i:i + 24]) + ",")
        out.append("    0 };")

    arr("k_recipes", js)
    names = []
    for i, (rel, b) in enumerate(sorted(sources.items())):
        arr(f"k_src{i}", b)
        names.append((rel, f"k_src{i}", len(b), sha(b)))
    out.append("const prep_embedded_file prep_embedded_sources[] = {")
    for rel, n, ln, h in names:
        out.append(f'    {{ "{rel}", {n}, {ln}u, "{h}" }},')
    out.append("    { 0, 0, 0u, 0 } };")
    out.append(f"const char *prep_embedded_recipes(size_t *len) {{ if (len) *len = {len(js)}u; return (const char *)k_recipes; }}")
    return ("\n".join(out) + "\n").encode()


# ---------------------------------------------------------------- fixtures (CI only)
# The fixture "issued" ASR archive is minted by the HOST interpreter and must later be reproduced byte for byte by the pinned
# CPython 3.12.10 embeddable runtime (zlib 1.3.1, the deflate of the issuing builds). A host whose deflate differs (CPython
# >= 3.14 on Windows links zlib-ng) mints an identity the pinned runtime can never reproduce (PRV-R09-D01, run 49127390022).
# The archive embeds the fixture server URL (PROVENANCE.json), so the host deflate is probed on the canonical URL below and
# minting is refused unless it yields the pinned zlib-1.x bytes (reproduced on CPython 3.12.16/zlib 1.3.1 and 3.15.2/zlib 1.4).
FIXTURE_PROBE_BASE_URL = "http://127.0.0.1:0"
FIXTURE_PROBE_ARCHIVE_SHA256 = "c367360ea6ea517a2a7178dc7c9b988207a6a76bc367f2b4083ac907976f5c26"
FIXTURE_PROBE_ARCHIVE_BYTES = 4487


def check_fixture_deflate(mp):
    import tempfile, zlib
    with tempfile.TemporaryDirectory() as d:
        arch = fixture_asr_archive(mp, d, FIXTURE_PROBE_BASE_URL)[0]
    if sha(arch) != FIXTURE_PROBE_ARCHIVE_SHA256 or len(arch) != FIXTURE_PROBE_ARCHIVE_BYTES:
        raise SystemExit(f"REFUSED: this interpreter's deflate does not reproduce the pinned fixture ASR probe archive "
                         f"({sha(arch)} {len(arch)} B != {FIXTURE_PROBE_ARCHIVE_SHA256} {FIXTURE_PROBE_ARCHIVE_BYTES} B; "
                         f"python {sys.version.split()[0]} zlib {zlib.ZLIB_VERSION}/{getattr(zlib, 'ZLIB_RUNTIME_VERSION', '?')} "
                         f"zlib-ng {getattr(zlib, 'ZLIBNG_VERSION', 'no')}); run the fixture tooling with a zlib-1.x interpreter "
                         f"(tools/prep/zip_identity_diag.py prints the per-member digests)")


def fixture_asr_archive(mp, out_dir, base_url):
    import prepare_asr_model as pam  # noqa: E402
    pam.windows_zip_host()
    up = os.path.join(out_dir, "upstream")
    os.makedirs(up, exist_ok=True)
    asr_bytes = hashlib.sha256(b"fixture-asr").digest() * 40000          # 1.28 MB, deterministic
    vad_bytes = hashlib.sha256(b"fixture-vad").digest() * 3000
    files = [("fixture.tzf", asr_bytes), ("silero_vad.onnx", vad_bytes)]
    for n, b in files:
        open(os.path.join(up, n), "wb").write(b)
    pk = {"role": "fixture", "package_id": "bb.asr.test.prep-fixture", "package_version": "1.0.0",
          "model": "PRV-R09 fixture model (not a model)", "languages": ["fa"],
          "source": {"repo": base_url, "revision": "fixture"}, "license_declared": "fixture",
          "asr_file": "fixture.tzf", "vad_file": "silero_vad.onnx",
          "files": [{"name": n, "url": f"{base_url}/upstream/{n}", "sha256": sha(b), "bytes": len(b)} for n, b in files],
          "decode": {"beam": 4, "threads": 4}}
    cache = os.path.join(out_dir, "fixture-cache")
    os.makedirs(os.path.join(cache, pk["package_id"]), exist_ok=True)
    for n, b in files:
        open(os.path.join(cache, pk["package_id"], n), "wb").write(b)
    pf = mp.model_files(cache, pk)
    arch = mp.zip_payload(pf)
    return arch, pk, pf, asr_bytes


def fixture(out_dir, base_url):
    """A complete fixture world: 'upstream' files, a fixture issued ASR model package (same make_packages functions,
    fixture key), a fixture runtime zip (a stub; tests run a host interpreter through the test seam) and a fixture
    toolchain of two tiny wheels, plus negative-control variants. No real weights."""
    sys.path.insert(0, os.path.join(ROOT, "engines", "asr", "packaging"))
    import make_packages as mp  # noqa: E402
    import ed25519_ref  # noqa: E402
    sys.path.insert(0, HERE)
    import prepare_asr_model as pam  # noqa: E402
    pam.windows_zip_host()
    seed = hashlib.sha256(b"blueberry.test-fixture.prv-r09.asr-model.v1 (public seed, test signing only)").digest()
    kid = "test-prv-r09-fixture-model"
    check_fixture_deflate(mp)
    arch, pk, pf, asr_bytes = fixture_asr_archive(mp, out_dir, base_url)
    up = os.path.join(out_dir, "upstream")
    mp.MODEL_ISSUE_REVISION = "fixture"   # the fixture copy of make_packages.py carries the same value (below)
    m = mp.model_manifest(pk, pf, arch, {"repository": "https://github.com/hassan-anari/Blueberry", "revision": "fixture"})
    mb = (json.dumps(m, indent=1, ensure_ascii=False) + "\n").encode()
    sig = (json.dumps({"alg": "ed25519", "key_id": kid,
                       "sig": ed25519_ref.sign(seed, mp.DOMAIN + b"\n" + mb).hex()}) + "\n").encode()
    iss = os.path.join(out_dir, "issued")
    os.makedirs(iss, exist_ok=True)
    open(os.path.join(iss, "fixture.manifest.json"), "wb").write(mb)
    open(os.path.join(iss, "fixture.manifest.json.sig"), "wb").write(sig)
    # fixture lock + fixture issued identity injected into the embedded tool copies (only in the fixture world)
    lock = {"note": "fixture", "engine": mp.LOCK["engine"], "packs": [pk]}
    mpsrc = read("engines/asr/packaging/make_packages.py").decode()
    real_rev = mpsrc.split('MODEL_ISSUE_REVISION = "')[1].split('"')[0]
    key = f'"{pk["package_id"]}@{pk["package_version"]}": "{sha(mb)}",'
    mpsrc = mpsrc.replace("MODEL_ISSUED_MANIFEST_SHA256 = {\n", "MODEL_ISSUED_MANIFEST_SHA256 = {\n    " + key + "\n", 1)
    mpsrc = mpsrc.replace(f'MODEL_ISSUE_REVISION = "{real_rev}"', 'MODEL_ISSUE_REVISION = "fixture"', 1)
    srcs = {"tools/prep/prepare_asr_model.py": read("tools/prep/prepare_asr_model.py"),
            "engines/asr/packaging/make_packages.py": mpsrc.encode(),
            "engines/asr/packaging/models.lock.json": (json.dumps(lock, indent=1) + "\n").encode(),
            "engines/asr/packaging/ed25519_ref.py": read("engines/asr/packaging/ed25519_ref.py"),
            "integrations/media_asr/issued/bb.asr.test.prep-fixture-1.0.0.manifest.json": mb,
            "integrations/media_asr/issued/bb.asr.test.prep-fixture-1.0.0.manifest.json.sig": sig}
    # fixture runtime: a zip with a marker file (the test seam supplies the interpreter); fixture toolchain wheels
    def mkzip(entries):
        buf = io.BytesIO()
        with zipfile.ZipFile(buf, "w", zipfile.ZIP_DEFLATED) as z:
            for n, b in entries:
                z.writestr(zipfile.ZipInfo(n, date_time=(2026, 12, 13, 0, 0, 0)), b)
        return buf.getvalue()
    rt = mkzip([("FIXTURE-RUNTIME.txt", b"fixture runtime\n"), ("python312._pth", b"python312.zip\n.\n")])
    open(os.path.join(up, "runtime.zip"), "wb").write(rt)
    w1 = mkzip([("bbprep_fixture_mod/__init__.py", b"VALUE = 42\n"),
                ("bbprep_fixture_mod-1.0.dist-info/METADATA", b"Name: bbprep-fixture-mod\nVersion: 1.0\n")])
    w2 = mkzip([("bbprep_fixture_data-1.0.data/data/FIXTURE_RT.dll.txt", b"stands for a runtime DLL copied to the env root\n"),
                ("bbprep_fixture_data/__init__.py", b""),
                ("bbprep_fixture_data-1.0.dist-info/METADATA", b"Name: bbprep-fixture-data\nVersion: 1.0\n")])
    wheels = []
    for n, b in (("bbprep_fixture_mod-1.0-py3-none-any.whl", w1), ("bbprep_fixture_data-1.0-py3-none-any.whl", w2)):
        open(os.path.join(up, n), "wb").write(b)
        with zipfile.ZipFile(io.BytesIO(b)) as z:
            inf = [i for i in z.infolist() if not i.is_dir()]
        wheels.append({"name": n.split("-")[0], "version": "1.0", "file": n, "url": f"{base_url}/upstream/{n}", "sha256": sha(b),
                       "bytes": len(b), "unpacked_bytes": sum(i.file_size for i in inf), "files": len(inf),
                       "max_file_bytes": max(i.file_size for i in inf), "max_path_chars": max(len(i.filename) for i in inf),
                       "data_dirs": sorted({i.filename.split("/")[0] for i in inf if ".data/" in i.filename})})
    # fixture "conversion": a stand-in for build_local_model_package.py that imports the toolchain and writes a tiny
    # package signed by a fixture key (exercises: toolchain env, step run, progress lines, output verification)
    conv = read("tests/prep/fixture_convert.py") if os.path.exists(os.path.join(ROOT, "tests/prep/fixture_convert.py")) else b""
    srcs["tests/prep/fixture_convert.py"] = conv
    runtime = {"id": "fixture-runtime-1", "url": f"{base_url}/upstream/runtime.zip", "sha256": sha(rt), "bytes": len(rt),
               "pth": "python312._pth", "zlib": "fixture"}
    asr = {"id": pk["package_id"], "version": pk["package_version"], "kind": "asr-model", "consumer": "asr", "role": "fixture",
           "title": pk["model"], "languages": ["fa"], "license_declared": "fixture", "redistribution": "fixture",
           "identity": {"manifest_sha256": sha(mb), "archive_sha256": m["archive"]["sha256"], "archive_bytes": len(arch),
                        "installed_bytes": m["archive"]["unpacked_bytes"],
                        "manifest": "integrations/media_asr/issued/bb.asr.test.prep-fixture-1.0.0.manifest.json",
                        "signature": "integrations/media_asr/issued/bb.asr.test.prep-fixture-1.0.0.manifest.json.sig",
                        "signer_key_id": kid},
           "requires": m.get("dependencies", []),
           "downloads": [{"name": f["name"], "url": f["url"], "sha256": f["sha256"], "bytes": f["bytes"],
                          "dest": f"cache/{pk['package_id']}/{f['name']}"} for f in pk["files"]],
           "runtime": runtime["id"], "toolchain": None,
           "sources": ["tools/prep/prepare_asr_model.py", "engines/asr/packaging/make_packages.py",
                       "engines/asr/packaging/models.lock.json", "engines/asr/packaging/ed25519_ref.py",
                       "integrations/media_asr/issued/bb.asr.test.prep-fixture-1.0.0.manifest.json",
                       "integrations/media_asr/issued/bb.asr.test.prep-fixture-1.0.0.manifest.json.sig"],
           "steps": [{"script": "tools/prep/prepare_asr_model.py",
                      "args": ["--cache", "{work}/cache", "--out", "{out}", "--package", f"{pk['package_id']}@{pk['package_version']}"]}],
           "output": {"manifest": f"{pk['package_id']}-{pk['package_version']}.manifest.json", "verify": "manifest_sha256"},
           "download_bytes": sum(f["bytes"] for f in pk["files"]), "disk_peak_bytes": 16 * MIB}
    conv_rec = {"id": "bb.test.prep-convert-fixture", "version": "1.0.0", "kind": "semantic-model", "consumer": "semantic",
                "role": "fixture", "title": "PRV-R09 fixture conversion", "languages": ["fa"], "license_declared": "fixture",
                "redistribution": "fixture",
                "identity": {"content_pins": {"fixture.onnx": sha(b"fixture-onnx:" + asr_bytes[:64])},
                             "signer_key_id": kid, "manifest_sha256": None},
                "requires": [], "downloads": [{"name": "fixture.tzf", "url": f"{base_url}/upstream/fixture.tzf",
                                               "sha256": sha(asr_bytes), "bytes": len(asr_bytes), "dest": "work/hf/fixture.tzf"}],
                "runtime": runtime["id"], "toolchain": "fixture-toolchain-1",
                "sources": ["tests/prep/fixture_convert.py", "engines/asr/packaging/ed25519_ref.py"],
                "steps": [{"script": "tests/prep/fixture_convert.py", "args": ["--work", "{work}/work", "--out", "{out}"]}],
                "output": {"manifest": "bb.test.prep-convert-fixture-1.0.0.manifest.json", "verify": "content_pins"},
                "download_bytes": len(asr_bytes), "disk_peak_bytes": 16 * MIB}
    doc = {"schema": "blueberry.prep_recipes.v1", "note": "FIXTURE (CI only)",
           "runtimes": {runtime["id"]: runtime},
           "toolchains": {"fixture-toolchain-1": {"runtime": runtime["id"], "wheels": wheels,
                                                  "download_bytes": sum(w["bytes"] for w in wheels),
                                                  "unpacked_bytes": sum(w["unpacked_bytes"] for w in wheels),
                                                  "max_path_chars": max(w["max_path_chars"] for w in wheels),
                                                  "system_requirements": []}},
           "sources": {rel: {"sha256": sha(b), "bytes": len(b)} for rel, b in sorted(srcs.items())},
           "recipes": [asr, conv_rec]}
    open(os.path.join(out_dir, "recipes.json"), "wb").write((json.dumps(doc, indent=1) + "\n").encode())
    sd = os.path.join(out_dir, "sources")
    for rel, b in srcs.items():
        p = os.path.join(sd, rel)
        os.makedirs(os.path.dirname(p), exist_ok=True)
        open(p, "wb").write(b)
    json.dump({"key_id": kid, "public_key_hex": ed25519_ref.public_key(seed).hex(), "expected_archive_sha256": m["archive"]["sha256"],
               "fixture_onnx_sha256": conv_rec["identity"]["content_pins"]["fixture.onnx"]},
              open(os.path.join(out_dir, "fixture-keys.json"), "w"), indent=1)
    print(f"fixture world written to {out_dir}")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--check", action="store_true")
    ap.add_argument("--fixture")
    ap.add_argument("--base-url", default="http://127.0.0.1:0")
    a = ap.parse_args()
    if a.fixture:
        fixture(os.path.abspath(a.fixture), a.base_url.rstrip("/"))
        return
    tc = json.load(open(TOOLCHAIN, encoding="utf-8"))
    js, sources = build(tc)
    cs = c_source(js, sources)
    if a.check:
        bad = [p for p, b in ((OUT_JSON, js), (OUT_C, cs)) if not os.path.exists(p) or open(p, "rb").read() != b]
        if bad:
            print("STALE generated outputs: " + ", ".join(os.path.relpath(p, ROOT) for p in bad))
            sys.exit(1)
        print("prep recipes and embedded sources are current")
        return
    os.makedirs(os.path.dirname(OUT_C), exist_ok=True)
    open(OUT_JSON, "wb").write(js)
    open(OUT_C, "wb").write(cs)
    print(f"wrote {os.path.relpath(OUT_JSON, ROOT)} ({len(js)} B) and {os.path.relpath(OUT_C, ROOT)} ({len(cs)} B, "
          f"{len(sources)} embedded sources)")


if __name__ == "__main__":
    main()
