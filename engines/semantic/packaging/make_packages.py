#!/usr/bin/env python3
"""Optional semantic packaging boundary (PH06-J01 J8). ENGINEERING / TEST ONLY.

    make_packages.py model   --onnx-dir DIR --license FILE --out DIST [--variant int8] [--version 1.0.0] [--source-sha SHA] [--run-url URL]
    make_packages.py runtime --plugin DLL --out DIST [--source-sha SHA] [--run-url URL]
    make_packages.py fixture --out DIST                              test-signed package of the committed FAKE model
    make_packages.py descriptor --onnx FILE --vocab FILE --variant V --out bbsem-model.json

model   : data package, kind "semantic-model" (class model, data only) in the D-PACKAGES schema-1 layout
          (packaging/manifests/package-manifest.v1.md): <id>-<ver>.zip, .manifest.json, .manifest.json.sig (Ed25519
          TEST key "test-j-semantic-model", refused by every production build). Contains the pinned ONNX + vocab +
          bbsem-model.json + PROVENANCE.json + upstream LICENSE. Built only inside CI from a locally converted model;
          the DIST/packages output MUST NOT be uploaded or published: weight redistribution is not authorised (G11).
runtime : the Tract provider plugin as an ENGINEERING ZIP plus a manifest PROPOSAL (not signed, not installable): no
          public semantic capability exists (no semantic@1 in contracts/v1) and the plugin is not a bbf module, so a
          native package would be a false activation claim (INTERFACE_PROPOSAL.md section P3).
Writes test-trust.json, SIZES.json and SHA256SUMS.txt beside the outputs.
"""
import argparse, hashlib, io, json, os, sys, zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import ed25519_ref  # noqa: E402

DOMAIN = b"blueberry.package-manifest.v1"
KEY_ID = "test-j-semantic-model"
SEED = hashlib.sha256(b"blueberry.test-fixture.j-semantic.model.v1 (public seed, test signing only)").digest()
PIN = {"model_id": "shenavasanj-v1.0", "repo": "Reza2kn/ShenavaSanj-v1.0", "revision": "c1f2c771b50e3febf38c095d2c2093063128e195",
       "int8": "ae0fce4fb1f818bac30efeaa7af2a2c3ecc1bd47947c69a8a7e71380a3694168",
       "fp32": "189cd1a588b9c7c18bb564a51638d0a5c65646d6d3aa4342a75e3eee89e3f6c2",
       "vocab": "8d960672ac78c1c4c7adcf44dcfe0a4a4073f24ae575fd4ad6b8c7c8d5493a3c"}
EXE = (".dll", ".exe", ".so", ".dylib", ".com", ".bat", ".cmd", ".ps1", ".scr", ".msi")


def sha256(b):
    return hashlib.sha256(b).hexdigest()


def fsha(p):
    h = hashlib.sha256()
    with open(p, "rb") as f:
        for b in iter(lambda: f.read(1 << 20), b""):
            h.update(b)
    return h.hexdigest()


def descriptor(onnx_name, onnx_bytes, onnx_sha, vocab_bytes, vocab_sha, variant):
    d = {"schema": "blueberry.internal.semantic_model.v1", "descriptor_version": 1, "model_id": PIN["model_id"], "repo": PIN["repo"],
         "revision": PIN["revision"], "variant": variant,
         "tokenizer": {"kind": "bert-wordpiece-uncased", "max_len": 64, "window_subwords": 62, "context_subwords": 16},
         "files": [{"role": "onnx", "name": onnx_name, "bytes": onnx_bytes, "sha256": onnx_sha},
                   {"role": "vocab", "name": "vocab.txt", "bytes": vocab_bytes, "sha256": vocab_sha}],
         "conversion": "engines/semantic/model/reference.py (PR #8, unchanged) torch 2.15.0+cpu, transformers 5.26.0, onnxruntime 1.32.0 quantize_dynamic QInt8 per_channel=False, opset 17"}
    return (json.dumps(d, indent=1) + "\n").encode()


# PH06-SEM-ACT03 (L2 preparation): deterministic archive mode. DEFLATE output depends on the zlib build (system zlib,
# zlib-ng, the copy bundled with CPython on Windows) and ZipInfo defaults depend on the OS (create_system 0 on Windows,
# 3 elsewhere), so a production-signed CONTENT manifest (L2) needs an archive whose bytes are a pure function of the file
# bytes: ZIP_STORED, entries in sorted byte order of their names, one fixed timestamp, fixed creator/extract versions,
# fixed attributes, no extra fields, no comment. The default (DEFLATE) stays for the existing TEST packages.
DETERMINISTIC = False
L2_DATE = (2026, 1, 1, 0, 0, 0)


def zip_payload(files):
    buf = io.BytesIO()
    if DETERMINISTIC:
        with zipfile.ZipFile(buf, "w", zipfile.ZIP_STORED) as z:
            for rel in sorted(files, key=lambda n: n.encode("utf-8")):
                zi = zipfile.ZipInfo(rel, date_time=L2_DATE)
                zi.compress_type = zipfile.ZIP_STORED
                zi.create_system = 3
                zi.create_version = 20
                zi.extract_version = 20
                zi.flag_bits = 0x800 if any(ord(c) > 127 for c in rel) else 0
                zi.external_attr = 0o100644 << 16
                zi.internal_attr = 0
                zi.extra = b""
                zi.comment = b""
                z.writestr(zi, files[rel])
            z.comment = b""
        return buf.getvalue()
    with zipfile.ZipFile(buf, "w", zipfile.ZIP_DEFLATED, compresslevel=6) as z:
        for rel in sorted(files):
            zi = zipfile.ZipInfo(rel, date_time=(2026, 12, 9, 0, 0, 0))
            zi.compress_type = zipfile.ZIP_DEFLATED
            zi.external_attr = 0o644 << 16
            z.writestr(zi, files[rel])
    return buf.getvalue()


def check_manifest(m):
    """mirror of src/packages/pkg_manifest.c rules for a model-class package (the C parser stays authoritative)"""
    allowed = {"schema", "id", "version", "kind", "title", "description", "license", "signing_class", "platforms", "core_api",
               "locales", "capabilities", "dependencies", "archive", "files", "source", "provenance"}
    assert set(m) <= allowed, set(m) - allowed
    assert m["kind"] == "semantic-model" and m["signing_class"] == "model"
    assert not any(f["path"].lower().endswith(EXE) for f in m["files"]), "data-only class may not list executables"
    assert sum(f["bytes"] for f in m["files"]) == m["archive"]["unpacked_bytes"]
    folded = [f["path"].lower() for f in m["files"]]
    assert len(set(folded)) == len(folded)
    for f in m["files"]:
        p = f["path"]
        assert p and not p.startswith("/") and "\\" not in p and ".." not in p.split("/") and ":" not in p, p


def sign(mbytes):
    sig = ed25519_ref.sign(SEED, DOMAIN + b"\n" + mbytes)
    assert ed25519_ref.verify(ed25519_ref.public_key(SEED), DOMAIN + b"\n" + mbytes, sig)
    return (json.dumps({"alg": "ed25519", "key_id": KEY_ID, "sig": sig.hex()}) + "\n").encode()


def emit(out, pid, ver, files, title, license_id, src, prov, desc):
    arch = zip_payload(files)
    m = {"schema": 1, "id": pid, "version": ver, "kind": "semantic-model", "title": title, "description": desc, "license": license_id,
         "signing_class": "model", "platforms": ["any"], "core_api": {"min": 1, "max": 1}, "locales": ["fa"], "source": src, "provenance": prov,
         "archive": {"url": f"{pid}-{ver}.zip", "sha256": sha256(arch), "bytes": len(arch), "unpacked_bytes": sum(len(v) for v in files.values())},
         "files": [{"path": rel, "sha256": sha256(files[rel]), "bytes": len(files[rel])} for rel in sorted(files)]}
    check_manifest(m)
    mb = (json.dumps(m, indent=1, ensure_ascii=False) + "\n").encode("utf-8")
    od = os.path.join(out, "packages", pid)
    os.makedirs(od, exist_ok=True)
    open(os.path.join(od, f"{pid}-{ver}.zip"), "wb").write(arch)
    open(os.path.join(od, f"{pid}-{ver}.manifest.json"), "wb").write(mb)
    open(os.path.join(od, f"{pid}-{ver}.manifest.json.sig"), "wb").write(sign(mb))
    return {"id": pid, "version": ver, "archive_bytes": len(arch), "archive_sha256": sha256(arch), "installed_bytes": m["archive"]["unpacked_bytes"],
            "manifest_sha256": sha256(mb), "files": {rel: {"bytes": len(files[rel]), "sha256": sha256(files[rel])} for rel in sorted(files)}}


def finish(out, entry):
    os.makedirs(out, exist_ok=True)
    json.dump({"keys": [{"key_id": KEY_ID, "public_key_hex": ed25519_ref.public_key(SEED).hex(), "allow": "model"}],
               "note": "fixture key derived from a public seed; refused by every production build (F-04, PH02-DEC-009)"},
              open(os.path.join(out, "test-trust.json"), "w"), indent=1)
    sp = os.path.join(out, "SIZES.json")
    sizes = json.load(open(sp)) if os.path.exists(sp) else {}
    sizes[entry["id"]] = entry
    json.dump(sizes, open(sp, "w"), indent=1)
    with open(os.path.join(out, "SHA256SUMS.txt"), "w") as s:
        for r, _, fs in sorted(os.walk(out)):
            for f in sorted(fs):
                if f in ("SHA256SUMS.txt",):
                    continue
                p = os.path.join(r, f)
                s.write(f"{fsha(p)}  {os.path.relpath(p, out).replace(os.sep, '/')}\n")
    print(json.dumps(entry, indent=1))


def cmd_model(a):
    onnx = os.path.join(a.onnx_dir, f"shenavasanj_{a.variant}.onnx")
    vocab = os.path.join(a.onnx_dir, "vocab.txt")
    ob, vb = open(onnx, "rb").read(), open(vocab, "rb").read()
    if sha256(ob) != PIN[a.variant] or sha256(vb) != PIN["vocab"]:
        raise SystemExit(f"refusing to package: {a.variant} ONNX {sha256(ob)} / vocab {sha256(vb)} are not the frozen pins")
    files = {f"shenavasanj_{a.variant}.onnx": ob, "vocab.txt": vb,
             "bbsem-model.json": descriptor(f"shenavasanj_{a.variant}.onnx", len(ob), sha256(ob), len(vb), sha256(vb), a.variant),
             "LICENSE-ShenavaSanj.txt": open(a.license, "rb").read(),
             "PROVENANCE.json": (json.dumps({"model": PIN, "upstream": f"https://huggingface.co/{PIN['repo']}/tree/{PIN['revision']}",
                                             "license_declared": "Apache-2.0 (upstream LICENSE + model card); training-data rights unverified",
                                             "redistribution": "NOT AUTHORISED (G11): engineering test acquisition only"}, indent=1) + "\n").encode()}
    src = {"repository": "https://github.com/hassan-anari/Blueberry", "revision": a.source_sha}
    prov = {"builder": "GitHub Actions (PH06-J01)", "run": a.run_url, "signing": "test fixture key (engineering only)",
            "redistribution": "not authorised; never published"}
    finish(a.out, emit(a.out, f"bb.semantic.shenavasanj-{a.variant}", a.version, files, f"ShenavaSanj-v1.0 {a.variant.upper()} (semantic model data)",
                       "Apache-2.0", src, prov, "Optional semantic-model data for the J-SEMANTIC provider (data only; no executable). Inactive: no public semantic capability."))


def cmd_fixture(a):
    fx = os.path.join(HERE, "..", "tests", "fixtures", "fake_model")
    files = {f: open(os.path.join(fx, f), "rb").read() for f in ("bbsem-model.json", "vocab.txt", "fake_int8.onnx")}
    src = {"repository": "https://github.com/hassan-anari/Blueberry", "revision": a.source_sha}
    finish(a.out, emit(a.out, "bb.semantic.test-fixture", "0.0.1", files, "J-SEMANTIC fake model (test fixture)", "CC0-1.0", src,
                       {"builder": "make_packages.py fixture", "signing": "test fixture key"}, "Test fixture: fake model for the fake provider."))


def cmd_runtime(a):
    dll = open(a.plugin, "rb").read()
    proposal = {"status": "PROPOSAL ONLY - not signed, not installable, no production trust change",
                "would_be": {"id": "bb.semantic.runtime.tract", "version": "0.2.0", "kind": "runtime", "signing_class": "native",
                             "platforms": ["windows-x64"], "module_abi": 1, "entry": "bb_sem_shenavasanj.dll",
                             "capabilities": ["semantic@1 (NOT DEFINED in contracts/v1 - needs owner-approved CR)"]},
                "blockers": ["no semantic@1 capability table in contracts/v1 / bbf_interop_v1.h",
                             "plugin exports the component-private bbss ABI, not bbf_module_entry (module ABI 1)",
                             "native trust class signing and N-12 gate pending"],
                "plugin_sha256": sha256(dll), "plugin_bytes": len(dll), "source_revision": a.source_sha, "run": a.run_url}
    files = {"bb_sem_shenavasanj.dll": dll, "runtime-package.proposal.json": (json.dumps(proposal, indent=1) + "\n").encode(),
             "NOTICE.txt": open(os.path.join(HERE, "NOTICE-runtime.txt"), "rb").read()}
    os.makedirs(os.path.join(a.out, "engineering"), exist_ok=True)
    z = zip_payload(files)
    zp = os.path.join(a.out, "engineering", "bbsem-runtime-tract-win64-engineering.zip")
    open(zp, "wb").write(z)
    finish(a.out, {"id": "bbsem-runtime-tract-win64-engineering", "zip_bytes": len(z), "zip_sha256": sha256(z), "plugin_bytes": len(dll),
                   "plugin_sha256": sha256(dll), "note": "engineering artifact; proposal manifest inside; not a package"})


def cmd_descriptor(a):
    ob, vb = open(a.onnx, "rb").read(), open(a.vocab, "rb").read()
    open(a.out, "wb").write(descriptor(os.path.basename(a.onnx), len(ob), sha256(ob), len(vb), sha256(vb), a.variant))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("cmd", choices=["model", "runtime", "fixture", "descriptor"])
    ap.add_argument("--onnx-dir"); ap.add_argument("--license"); ap.add_argument("--variant", default="int8")
    ap.add_argument("--plugin"); ap.add_argument("--onnx"); ap.add_argument("--vocab")
    ap.add_argument("--out", required=True); ap.add_argument("--source-sha", default="unknown"); ap.add_argument("--run-url", default="")
    # PH06-SEM-FP32-I04: a rebuild with different bytes gets a NEW version (never the historical 1.0.0); default unchanged
    ap.add_argument("--version", default="1.0.0")
    ap.add_argument("--deterministic", action="store_true", help="L2: ZIP_STORED, fixed order/timestamps/attributes (a new version is required)")
    a = ap.parse_args()
    global DETERMINISTIC
    DETERMINISTIC = a.deterministic
    {"model": cmd_model, "runtime": cmd_runtime, "fixture": cmd_fixture, "descriptor": cmd_descriptor}[a.cmd](a)


if __name__ == "__main__":
    main()
