#!/usr/bin/env python3
"""Packaging rule tests (PH05-M01 M8): canonical single identity, GPU package consuming the canonical bb.director,
immutable versions, exact dependency resolution, deterministic packaging metadata, tamper detection.
Uses stand-in payload bytes; real binaries are covered by the CI package steps. usage: test_packaging.py <repo_root>"""
import hashlib, json, pathlib, shutil, subprocess, sys, tempfile

HERE = pathlib.Path(__file__).resolve().parent
ROOT = pathlib.Path(sys.argv[1]) if len(sys.argv) > 1 else HERE.parent.parent
PACKS = ROOT / "engines/director/packs"
PY = sys.executable
results = []


def case(name, ok, detail=""):
    results.append(ok)
    print(f"CASE {name:58s} {'PASS' if ok else 'FAIL'} {detail}")


def run(*a):
    p = subprocess.run([PY, *map(str, a)], capture_output=True, text=True)
    return p.returncode, p.stdout + p.stderr


def pkg(out, **kw):
    a = [HERE / "package.py", "--version", kw.pop("version", "0.5.0"), "--out", out, "--source-sha", "0" * 40]
    for k, v in kw.items():
        a += [f"--{k.replace('_', '-')}"] + (v if isinstance(v, list) else [v])
    return run(*a)


def check(*dists, root, expect=None):
    a = [HERE / "check_packages.py", *dists, root] + (["--expect-identity", expect] if expect else [])
    return run(*a)


def sums(d):
    return (pathlib.Path(d) / "SHA256SUMS.txt").read_text()


def main():
    t = pathlib.Path(tempfile.mkdtemp(prefix="bbpkg "))
    try:
        dll = t / "bb_director.dll"; dll.write_bytes(b"MZ stand-in director engine " * 64)
        dll2 = t / "other" / "bb_director.dll"; dll2.parent.mkdir(); dll2.write_bytes(b"MZ a different build " * 64)
        gdll = t / "bb3d_gpu_r3d.dll"; gdll.write_bytes(b"MZ stand-in gpu backend " * 64)
        lic = t / "NOTICES.txt"; lic.write_text("notices\n")
        rc, o = pkg(t / "cpu", engine_dll=str(dll), packs=str(PACKS), licenses=[str(lic)])
        case("producer.builds_canonical_packages", rc == 0 and "bb.director@0.5.0" in o, o.strip().splitlines()[0] if o.strip() else o)
        rc, _ = pkg(t / "cpu_again", engine_dll=str(dll), packs=str(PACKS), licenses=[str(lic)])
        case("producer.deterministic_metadata_same_inputs", rc == 0 and sums(t / "cpu") == sums(t / "cpu_again"), "zip, manifest, signature and packages.json byte-identical")
        rc, o = pkg(t / "gpu", gpu_dll=str(gdll), gpu_licenses=[str(lic)], canonical=str(t / "cpu"))
        gfiles = sorted(p.name for p in (t / "gpu").iterdir())
        case("gpu.publishes_only_backend", rc == 0 and not any(f.startswith("bb.director-") for f in gfiles)
             and any(f.startswith("bb.director.gpu.r3d-0.5.0") for f in gfiles), " ".join(gfiles))
        gm = json.loads((t / "gpu" / "bb.director.gpu.r3d-0.5.0.manifest.json").read_text())
        gmeta = json.loads((t / "gpu" / "packages.json").read_text())
        cmeta = json.loads((t / "cpu" / "packages.json").read_text())
        crow = next(r for r in cmeta["packages"] if r["id"] == "bb.director")
        case("gpu.depends_on_canonical_director", gm.get("dependencies") == [{"id": "bb.director", "version": "0.5.0"}]
             and gmeta["requires"][0]["manifest_sha256"] == crow["manifest_sha256"] and gmeta["requires"][0]["archive_sha256"] == crow["archive_sha256"])
        rc, o = pkg(t / "gpu_bad", gpu_dll=str(gdll), engine_dll=str(dll), canonical=str(t / "cpu"))
        case("gpu.refuses_to_repackage_director", rc != 0 and "must not be combined" in o)
        rc, o = pkg(t / "gpu_bad2", gpu_dll=str(gdll), engine_dll=str(dll))
        case("gpu.refuses_without_canonical", rc != 0 and "--canonical" in o)
        rc, o = pkg(t / "gpu_bad3", gpu_dll=str(gdll), canonical=str(t / "cpu"), version="0.5.1")
        case("gpu.refuses_missing_canonical_version", rc != 0 and "not found" in o)
        tam = t / "cpu_tampered_meta"; shutil.copytree(t / "cpu", tam)
        m = json.loads((tam / "packages.json").read_text()); next(r for r in m["packages"] if r["id"] == "bb.director")["manifest_sha256"] = "0" * 64
        (tam / "packages.json").write_text(json.dumps(m))
        rc, o = pkg(t / "gpu_bad4", gpu_dll=str(gdll), canonical=str(tam))
        case("gpu.refuses_canonical_identity_mismatch", rc != 0 and "does not match" in o)

        rc, o = check(t / "cpu", t / "gpu", root=t / "root a" / "packages", expect=t / "cpu" / "packages.json")
        case("install.cpu_plus_gpu_canonical", rc == 0 and "fail=0" in o and "identity bb.director@0.5.0" in o, o.strip().splitlines()[-1])
        rc, o = check(t / "cpu", root=t / "root cpu" / "packages", expect=t / "cpu" / "packages.json")
        case("install.cpu_only_canonical", rc == 0 and "fail=0" in o and not (t / "root cpu" / "packages" / "bb.director.gpu.r3d").exists(), o.strip().splitlines()[-1])
        ri = t / "root a" / "packages" / "bb.director" / "0.5.0" / "bb_director.dll"
        case("install.same_bytes_in_both_layouts", ri.read_bytes() == (t / "root cpu" / "packages" / "bb.director" / "0.5.0" / "bb_director.dll").read_bytes() == dll.read_bytes())
        rc, o = check(t / "cpu", t / "gpu", root=t / "root a" / "packages")
        case("install.idempotent_identical_reinstall", rc == 0 and "fail=0" in o, o.strip().splitlines()[-1])

        rc, _ = pkg(t / "competing", engine_dll=str(dll2), packs=str(PACKS), licenses=[str(lic)])
        rc, o = check(t / "cpu", t / "competing", root=t / "root b" / "packages")
        case("immutable.competing_package_same_version_rejected", rc != 0 and "competing package for bb.director@0.5.0" in o)
        rc, o = check(t / "competing", root=t / "root a" / "packages")
        case("immutable.installed_version_never_overwritten", rc != 0 and "already installed with different content" in o
             and ri.read_bytes() == dll.read_bytes())
        rc, o = check(t / "gpu", root=t / "root c" / "packages")
        case("deps.unresolved_dependency_rejected", rc != 0 and "unresolved dependency bb.director@0.5.0" in o)
        rc, _ = pkg(t / "cpu051", engine_dll=str(dll), packs=str(PACKS), licenses=[str(lic)], version="0.5.1")
        rc, o = check(t / "cpu051", t / "gpu", root=t / "root d" / "packages")
        case("deps.other_version_does_not_satisfy_exact_pin", rc != 0 and "unresolved dependency bb.director@0.5.0" in o)
        rc, o = check(t / "competing", t / "gpu", root=t / "root e" / "packages", expect=t / "cpu" / "packages.json")
        case("identity.non_canonical_director_detected", rc != 0 and "FAIL identity bb.director@0.5.0" in o)
        tz = t / "cpu_tampered_zip"; shutil.copytree(t / "cpu", tz)
        z = tz / "bb.director-0.5.0.zip"; b = bytearray(z.read_bytes()); b[-30] ^= 1; z.write_bytes(bytes(b))
        rc, o = check(tz, root=t / "root f" / "packages")
        case("tamper.archive_hash_rejected_nothing_installed", rc != 0 and "archive hash/bytes" in o and not (t / "root f" / "packages" / "bb.director" / "0.5.0" / "bb_director.dll").exists())
        # PH05-M02 F2: every manifest uses only the top-level keys src/packages/pkg_manifest.c accepts for schema 1; the asset
        # identity (SHA-256 of pack.json) is kept inside the free-form provenance object; pack version = package version
        top = {"schema", "id", "version", "kind", "title", "description", "license", "signing_class", "platforms", "core_api", "module_abi",
               "locales", "capabilities", "dependencies", "archive", "files", "entry", "source", "provenance"}
        mans = [json.loads(p.read_text(encoding="utf-8")) for d in (t / "cpu", t / "gpu") for p in sorted(d.glob("*.manifest.json"))]
        extra = {f"{m['id']}@{m['version']}": sorted(set(m) - top) for m in mans if set(m) - top}
        case("schema1.no_undeclared_top_level_keys", len(mans) == 4 and not extra, json.dumps(extra))
        okid = True
        for m in mans:
            if m["kind"] != "asset-pack":
                continue
            pj = PACKS / m["id"] / m["version"] / "pack.json"
            okid &= pj.is_file() and m["provenance"].get("pack_identity_sha256") == hashlib.sha256(pj.read_bytes()).hexdigest() \
                and json.loads(pj.read_text(encoding="utf-8"))["version"] == m["version"]
        case("schema1.asset_identity_in_provenance", okid and any(m["kind"] == "asset-pack" for m in mans))
    finally:
        shutil.rmtree(t, ignore_errors=True)
    print(f"SUMMARY test_packaging pass={sum(results)} fail={len(results) - sum(results)}")
    return 0 if results and all(results) else 1


if __name__ == "__main__":
    sys.exit(main())
