#!/usr/bin/env python3
"""Build the optional Director packages (PH05-M01 M8) in the accepted package-manifest schema 1 layout
(packaging/manifests/package-manifest.v1.md) with TEST signatures only.

usage (canonical producer, Windows CPU job only):
         package.py --engine-dll bb_director.dll --packs engines/director/packs --version 0.5.1 --out dist [--source-sha SHA]
       (optional GPU backend, consumes the canonical packages; never re-packages bb.director):
         package.py --gpu-dll bb3d_gpu_r3d.dll --gpu-licenses ... --canonical <dir with canonical packages> --version 0.5.1 --out dist_gpu

One authoritative package per id@version: bb.director and the asset packs are produced once (CPU job); the GPU job
downloads them, verifies them and publishes only bb.director.gpu.r3d, whose manifest depends on bb.director@<version>.

Produces, per package, <id>-<version>.zip (deterministic: sorted entries, fixed timestamps), <id>-<version>.manifest.json
(schema 1: files inventory + archive hash/bytes/unpacked_bytes) and <id>-<version>.manifest.json.sig
(Ed25519 envelope over "blueberry.package-manifest.v1\\n" + manifest bytes) signed by the fixed-seed CI key
"test-director-ci". Test keys are never trusted by a production build (trust-policy.md F-04); no production signing.
Also writes packages.json (sizes, hashes) and SHA256SUMS.txt.
"""
import argparse, hashlib, json, os, pathlib, sys, zipfile

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
from ed25519_test import keypair_from_seed, sign  # noqa: E402

TEST_KEY_ID = "test-director-ci"
TEST_SEED = hashlib.sha256(b"blueberry phase05 director CI test key (never trusted in production)").digest()
DOMAIN = b"blueberry.package-manifest.v1\n"
ZIP_TIME = (2026, 1, 1, 0, 0, 0)


def sha(b):
    return hashlib.sha256(b).hexdigest()


def build(out, pid, version, kind, sclass, files, license_, provenance, platforms, extra):
    """files: list of (relpath, bytes)"""
    files = sorted(files, key=lambda x: x[0])
    inv = [{"path": p, "sha256": sha(b), "bytes": len(b)} for p, b in files]
    zpath = out / f"{pid}-{version}.zip"
    with zipfile.ZipFile(zpath, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        for p, b in files:
            zi = zipfile.ZipInfo(p, ZIP_TIME)
            zi.compress_type = zipfile.ZIP_DEFLATED
            zi.external_attr = 0o644 << 16
            z.writestr(zi, b)
    zb = zpath.read_bytes()
    man = {"schema": 1, "id": pid, "version": version, "kind": kind, "signing_class": sclass, "license": license_,
           "source": "https://github.com/hassan-anari/Blueberry", "provenance": provenance, "platforms": platforms,
           "core_api": {"min": 1, "max": 1}}
    man.update(extra)
    man["archive"] = {"url": zpath.name, "sha256": sha(zb), "bytes": len(zb), "unpacked_bytes": sum(len(b) for _, b in files)}
    man["files"] = inv
    mb = (json.dumps(man, indent=1, ensure_ascii=False) + "\n").encode("utf-8")
    mpath = out / f"{pid}-{version}.manifest.json"
    mpath.write_bytes(mb)
    sk, pk = keypair_from_seed(TEST_SEED)
    sig = {"alg": "ed25519", "key_id": TEST_KEY_ID, "sig": sign(sk, pk, DOMAIN + mb).hex()}
    (out / f"{pid}-{version}.manifest.json.sig").write_text(json.dumps(sig) + "\n", encoding="utf-8")
    return {"id": pid, "version": version, "kind": kind, "class": sclass, "archive": zpath.name, "archive_sha256": sha(zb),
            "compressed_bytes": len(zb), "installed_bytes": man["archive"]["unpacked_bytes"], "files": len(inv),
            "manifest_sha256": sha(mb)}


def pe_imports(b):
    """PH05-M-GPU01: DLL names imported (import + delay-import tables) by a PE32+ image (same rule the 1.5 package
    manager applies at install, src/packages/pkg_runtime.c pe_imports)."""
    import struct
    if b[:2] != b"MZ":
        raise SystemExit("not a PE image")
    pe = struct.unpack_from("<I", b, 0x3C)[0]
    if b[pe:pe + 4] != b"PE\0\0":
        raise SystemExit("not a PE image")
    nsec = struct.unpack_from("<H", b, pe + 6)[0]
    optsz = struct.unpack_from("<H", b, pe + 20)[0]
    opt = pe + 24
    magic = struct.unpack_from("<H", b, opt)[0]
    dd = opt + (112 if magic == 0x20B else 96)
    secs = []
    for i in range(nsec):
        o = opt + optsz + 40 * i
        vs, va, rs, ro = struct.unpack_from("<IIII", b, o + 8)
        secs.append((va, max(vs, rs), ro))

    def off(rva):
        for va, sz, ro in secs:
            if va <= rva < va + sz:
                return rva - va + ro
        return None

    def cstr(o):
        e = b.index(b"\0", o)
        return b[o:e].decode("ascii")
    names = []
    for idx, ent in ((1, 20), (13, 32)):
        rva, size = struct.unpack_from("<II", b, dd + 8 * idx)
        if not rva:
            continue
        o = off(rva)
        while o is not None:
            nrva = struct.unpack_from("<I", b, o + (12 if idx == 1 else 4))[0]
            if not nrva:
                break
            n = cstr(off(nrva))
            if n.lower() not in [x.lower() for x in names]:
                names.append(n)
            o += ent
    return names


def tree(root, prefix=""):
    root = pathlib.Path(root)
    return [(prefix + str(p.relative_to(root)).replace(os.sep, "/"), p.read_bytes()) for p in sorted(root.rglob("*")) if p.is_file()]


def main():
    a = argparse.ArgumentParser()
    a.add_argument("--engine-dll")
    a.add_argument("--engine-manifest", help="PH05-M-ADOPT01: describe() output (dir_describe) signed as engine.manifest.json; "
                   "required by the native contract 1.5.0 package manager (N-12) for a native engine package")
    a.add_argument("--canonical", help="directory holding the canonical bb.director package this GPU package depends on")
    a.add_argument("--gpu-dll", help="PH05-M01/M02 path (0.5.x, kind runtime with a DLL entry): refused by the 1.5 package manager")
    a.add_argument("--gpu-runtime-dll", help="PH05-M-GPU01: bb3d_gpu_r3d.dll packaged as a native contract 1.5.0 runtime library package "
                   "(entry runtime.manifest.json, interface bb3d_gpu@2, no Mesa, unload_policy lease)")
    a.add_argument("--gpu-licenses", nargs="*", default=[])
    a.add_argument("--packs")
    a.add_argument("--licenses", nargs="*", default=[])
    a.add_argument("--version", required=True)
    a.add_argument("--platform", default="windows-x64", help="engine package platform (non-Windows only for local engineering runs)")
    a.add_argument("--engine-entry", default="bb_director.dll", help="entry file name inside the engine package")
    a.add_argument("--out", required=True)
    a.add_argument("--source-sha", default="")
    a.add_argument("--task", default="PH05-M01/M02",
                   help="provenance.task recorded in every manifest this run signs (QA03 Q3-02: the producing task; 0.6.0 and "
                        "earlier keep their historical value, they are never re-signed)")
    a.add_argument("--packs-source-sha", default=None,
                   help="provenance source_sha recorded in the asset-pack manifests (default --source-sha). PH05-M02: asset packs "
                        "keep one immutable identity per id@version, so they are re-produced with the revision that defined them")
    o = a.parse_args()
    out = pathlib.Path(o.out); out.mkdir(parents=True, exist_ok=True)
    prov = {"repository": "hassan-anari/Blueberry", "source_sha": o.source_sha, "task": o.task, "signing": "TEST ONLY (test-director-ci)"}
    rows = []
    requires = []
    if o.canonical and (o.engine_dll or o.packs):
        a.error("--canonical consumes the authoritative bb.director/asset packages; it must not be combined with --engine-dll/--packs")
    if o.gpu_runtime_dll:
        dll = pathlib.Path(o.gpu_runtime_dll).read_bytes()
        if dll[:4] == b"\x7fELF":   # local Linux engineering runs only (the product runtime is windows-x64)
            import subprocess
            out_ = subprocess.run(["readelf", "-d", o.gpu_runtime_dll], capture_output=True, text=True).stdout
            imps = [l.split("[")[1].split("]")[0] for l in out_.splitlines() if "(NEEDED)" in l]
        else:
            imps = pe_imports(dll)
        bad = [n for n in imps if n.lower().startswith(("vcruntime", "msvcp", "concrt", "vccorlib"))]
        if bad:
            sys.exit(f"bb3d_gpu_r3d.dll imports a Visual C++ runtime ({bad}); it must be closed over system DLLs only")
        sysimp = sorted([(n.lower() if not dll[:4] == b"\x7fELF" else n) for n in imps if not n.lower().startswith(("api-ms-win-", "ext-ms-win-"))])
        tc = [n for n in sysimp if n.startswith(("libgcc", "libwinpthread", "libstdc++", "libssp"))]
        if tc:
            sys.exit(f"toolchain runtime imported ({tc}): link the GPU runtime with -static-libgcc and static winpthreads")
        mesa = [n for n in ("libgallium_wgl.dll", "libglapi.dll", "dxil.dll") if n in sysimp]
        if mesa:
            sys.exit(f"Mesa library imported ({mesa}): Mesa is never part of the product package (OD-7)")
        rt = {"schema": "blueberry.runtime_manifest.v1", "runtime_id": "bb.director.gpu.r3d", "version": o.version, "platform": o.platform,
              "libraries": [{"path": "bb3d_gpu_r3d.dll", "role": "interface"}],
              "interface": {"library": "bb3d_gpu_r3d.dll", "symbol": "bb3d_gpu_get_backend", "abi": "bb3d_gpu@2"},
              "system_imports": sysimp, "unload_policy": "lease", "shadows_system": [],
              "provenance": {"upstream": "R3D v0.11.0 86303391c92e32418181a8133848a15ba02f060d + raylib c1ab645ca298a2801097931d1079b10ff7eb9df8 (Zlib)",
                             "opengl": "system OpenGL driver (opengl32.dll from System32); Mesa is not shipped (OD-7)"}}
        rtb = (json.dumps(rt, indent=1) + "\n").encode("utf-8")
        files = [("bb3d_gpu_r3d.dll", dll), ("runtime.manifest.json", rtb)] + [("licenses/" + pathlib.Path(l).name, pathlib.Path(l).read_bytes()) for l in o.gpu_licenses]
        prov_rt = dict(prov, task="PH05-M-GPU01")
        rows.append(build(out, "bb.director.gpu.r3d", o.version, "runtime", "native", files, "Zlib AND MIT", prov_rt, [o.platform],
                          {"module_abi": 1, "entry": "runtime.manifest.json",
                           "title": {"en": "Director optional GPU renderer runtime (R3D v0.11.0 + raylib, bb3d_gpu@2)"}}))
        meta = {"test_key_id": TEST_KEY_ID, "test_public_key": keypair_from_seed(TEST_SEED)[1].hex(), "packages": rows}
        (out / "packages.json").write_text(json.dumps(meta, indent=1) + "\n", encoding="utf-8")
        with open(out / "SHA256SUMS.txt", "w", encoding="utf-8") as f:
            for p in sorted(out.iterdir()):
                if p.name != "SHA256SUMS.txt":
                    f.write(f"{sha(p.read_bytes())}  {p.name}\n")
        for r in rows:
            print(f"{r['id']}@{r['version']} {r['kind']} zip {r['compressed_bytes']} B installed {r['installed_bytes']} B files {r['files']} sha256 {r['archive_sha256']}")
        print("system_imports " + " ".join(sysimp))
        return
    if not o.canonical and not o.engine_dll:
        a.error("either --engine-dll (canonical producer) or --canonical + --gpu-dll (GPU backend) is required")
    if o.gpu_dll and not o.canonical:
        a.error("--gpu-dll must be built against --canonical packages (one authoritative bb.director per version)")
    if o.canonical:
        if not o.gpu_dll:
            a.error("--canonical requires --gpu-dll")
        cdir = pathlib.Path(o.canonical)
        cmeta = json.loads((cdir / "packages.json").read_text(encoding="utf-8"))
        mf = cdir / f"bb.director-{o.version}.manifest.json"
        if not mf.is_file():
            sys.exit(f"canonical bb.director@{o.version} manifest not found in {cdir}")
        mb = mf.read_bytes(); m = json.loads(mb)
        row = next((r for r in cmeta["packages"] if r["id"] == "bb.director" and r["version"] == o.version), None)
        if not row or row["manifest_sha256"] != sha(mb) or m["archive"]["sha256"] != sha((cdir / m["archive"]["url"]).read_bytes()):
            sys.exit("canonical bb.director package does not match its packages.json / archive")
        if cmeta["test_public_key"] != keypair_from_seed(TEST_SEED)[1].hex():
            sys.exit("canonical packages were signed with a different test key")
        requires.append({"id": "bb.director", "version": o.version, "manifest_sha256": row["manifest_sha256"], "archive_sha256": row["archive_sha256"]})
    caps = ["director@1"]
    if o.engine_dll:
        eng = [(o.engine_entry, pathlib.Path(o.engine_dll).read_bytes())] + [("licenses/" + pathlib.Path(l).name, pathlib.Path(l).read_bytes()) for l in o.licenses]
        if o.engine_manifest:
            emb = pathlib.Path(o.engine_manifest).read_bytes()
            em = json.loads(emb)
            if em.get("module_id") != "bb.director" or em.get("version") != o.version:
                sys.exit(f"engine manifest names {em.get('module_id')}@{em.get('version')}, package is bb.director@{o.version}")
            eng.append(("engine.manifest.json", emb))
            # the package manifest's capabilities equal the engine manifest's provides (N-12); PH05-DS-I01 0.7.0 adds
            # director_view@1 there only when the engine was built with DIR_ADVERTISE_VIEW
            caps = [p["id"] for p in em.get("provides", [])] or caps
        rows.append(build(out, "bb.director", o.version, "director-engine", "native", eng, "MIT", prov, [o.platform],
                          {"module_abi": 1, "entry": o.engine_entry, "capabilities": caps, "locales": ["any"],
                           "title": ({"en": "Director 3D engine (CPU, optional GPU runtime)", "fa": "موتور کارگردان سه‌بعدی (CPU، اجرای اختیاری GPU)"}
                                     if "director_view@1" in caps and tuple(int(x) for x in o.version.split("-")[0].split(".")) >= (0, 8, 0)
                                     else {"en": "Director 3D engine (CPU)", "fa": "موتور کارگردان سه‌بعدی"})}))
    if o.gpu_dll:
        gpu = [("bb3d_gpu_r3d.dll", pathlib.Path(o.gpu_dll).read_bytes())] + [("licenses/" + pathlib.Path(l).name, pathlib.Path(l).read_bytes()) for l in o.gpu_licenses]
        rows.append(build(out, "bb.director.gpu.r3d", o.version, "runtime", "native", gpu, "Zlib AND MIT", prov, ["windows-x64"],
                          {"module_abi": 1, "entry": "bb3d_gpu_r3d.dll", "dependencies": [{"id": "bb.director", "version": o.version}],
                           "title": {"en": "Director optional GPU renderer (R3D v0.11.0 + raylib)"}}))
    packs = pathlib.Path(o.packs) if o.packs else None
    for pid in (("bb.materials.core", "bb.assets.interior") if packs else ()):
        # exactly one source revision per pack id; the package version IS the pack version (pack.json "version"), so the
        # store path <id>/<version>/payload/pack.json agrees with the pin (id, version, SHA-256(pack.json)) (PH05-M02 F2/F3)
        vdirs = sorted(d for d in (packs / pid).iterdir() if (d / "pack.json").is_file())
        if len(vdirs) != 1:
            sys.exit(f"{pid}: expected exactly one source revision, found {[d.name for d in vdirs]}")
        pdir = vdirs[0]
        pj = json.loads((pdir / "pack.json").read_text(encoding="utf-8"))
        if pj.get("id") != pid or pj.get("version") != pdir.name:
            sys.exit(f"{pdir}: pack.json id/version {pj.get('id')}@{pj.get('version')} differs from its directory")
        # PH05-DS-I01: the accepted packs 1.0.1 keep their one immutable identity, so their provenance keeps the task that
        # defined them ("PH05-M01/M02") whatever --task this run records for a new engine version
        # F2: package-manifest schema 1 allows no undeclared top-level keys; the asset-content identity (SHA-256 of
        # pack.json, the value scenes pin) is recorded inside the free-form "provenance" object instead
        extra = {"title": pj.get("title", {})}
        deps = []
        for d in pj.get("dependencies", []):
            did, _, dver = d.partition("@")
            deps.append({"id": did, "version": dver})
        if deps:
            extra["dependencies"] = deps
        rows.append(build(out, pid, pj["version"], "asset-pack", "asset", tree(pdir), pj.get("license", "CC0-1.0"),
                          dict(prov, task="PH05-M01/M02", source_sha=o.packs_source_sha if o.packs_source_sha is not None else o.source_sha, inventory=pj.get("provenance"), pack_identity_sha256=sha((pdir / "pack.json").read_bytes())), ["any"], extra))
    (out / "packages.json").write_text(json.dumps({"test_key_id": TEST_KEY_ID, "test_public_key": keypair_from_seed(TEST_SEED)[1].hex(), "packages": rows, **({"requires": requires} if requires else {})}, indent=1) + "\n", encoding="utf-8")
    sums = "".join(f"{sha((out / f).read_bytes())}  {f}\n" for f in sorted(os.listdir(out)) if f != "SHA256SUMS.txt")
    (out / "SHA256SUMS.txt").write_text(sums, encoding="utf-8")
    for r in rows:
        print(f"{r['id']}@{r['version']} {r['class']:6s} zip {r['compressed_bytes']} B installed {r['installed_bytes']} B files {r['files']} sha256 {r['archive_sha256']}")


if __name__ == "__main__":
    main()
