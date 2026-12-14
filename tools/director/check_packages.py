#!/usr/bin/env python3
"""Check the Director packages against package-manifest schema 1 rules (packaging/manifests/package-manifest.v1.md),
verify TEST signatures, archive hashes and inventories, and extract each package into a clean packages root
(<root>/<id>/<version>/) exactly as the inventory says.
usage: check_packages.py <dist> [<dist> ...] <clean_packages_root> [--report r.json] [--expect-identity packages.json]
Several dists form one catalogue (e.g. the canonical CPU dist + the GPU backend dist). Checked in addition:
 - immutability: one id@version has exactly one manifest across all dists ("competing package" otherwise), and an
   id@version already present in the packages root must be byte-identical to the one being installed;
 - dependency resolution: every dependency names a strict version present in the catalogue (exact match);
 - --expect-identity: every package listed there is present with the same manifest and archive SHA-256.
This is a rule-level check of the documented format; it is NOT the bbf_pkg import path (NOT RUN: see TEST_EVIDENCE.md)."""
import hashlib, json, pathlib, re, sys, zipfile

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
from ed25519_test import verify  # noqa: E402

CLASS = {"native_module": "native", "asr-runtime": "native", "media-component": "native", "director-engine": "native", "hw-accel": "native",
         "runtime": "native", "asr-model": "model", "language-pack": "model", "3d-asset": "asset", "asset-pack": "asset", "emoji": "asset",
         "subtitle-template": "data", "font": "data", "template-pack": "data", "catalog": "data", "placeholder": "placeholder"}
ALLOWED = {"schema", "id", "version", "kind", "signing_class", "license", "source", "provenance", "platforms", "core_api", "module_abi", "entry",
           "capabilities", "locales", "dependencies", "archive", "files", "title", "description"}   # = src/packages/pkg_manifest.c (schema 1); PH05-M02 F2
SEMVER = re.compile(r"^(0|[1-9]\d*)\.(0|[1-9]\d*)\.(0|[1-9]\d*)(?:-[0-9A-Za-z.-]+)?(?:\+[0-9A-Za-z.-]+)?$")
EXEC = (".dll", ".exe", ".so", ".dylib", ".bat", ".cmd", ".ps1", ".scr", ".com")


def main():
    args, opts, i = [], {}, 1
    while i < len(sys.argv):
        if sys.argv[i] in ("--report", "--expect-identity"): opts[sys.argv[i]] = sys.argv[i + 1]; i += 2
        else: args.append(sys.argv[i]); i += 1
    if len(args) < 2:
        print(__doc__); return 2
    dists, root = [pathlib.Path(a) for a in args[:-1]], pathlib.Path(args[-1])
    report = opts.get("--report")
    rows, fails = [], 0
    entries, seen = [], {}
    for dist in dists:
        meta = json.loads((dist / "packages.json").read_text(encoding="utf-8"))
        for mf in sorted(dist.glob("*.manifest.json")):
            mb = mf.read_bytes(); m = json.loads(mb); key = f"{m.get('id')}@{m.get('version')}"
            if key in seen:
                if seen[key] != hashlib.sha256(mb).hexdigest():
                    fails += 1; rows.append({"package": key, "class": "", "ok": False, "errors": [f"competing package for {key} in {dist}"]})
                    print(f"FAIL {key} competing package for {key} in {dist} (manifest differs from the first one)")
                continue   # identical duplicate: same package, consumed once
            seen[key] = hashlib.sha256(mb).hexdigest()
            entries.append((dist, mf, mb, m, bytes.fromhex(meta["test_public_key"])))
    for dist, mf, mb, m, pk in entries:
        errs = []
        unknown = set(m) - ALLOWED
        if unknown: errs.append(f"unknown keys {sorted(unknown)}")
        if m.get("schema") != 1: errs.append("schema != 1")
        if not re.match(r"^[a-z0-9][a-z0-9._-]*$", m.get("id", "")) or ".." in m["id"] or m["id"].endswith(".") or len(m["id"]) >= 128: errs.append("bad id")
        if not SEMVER.match(m.get("version", "")): errs.append("version not canonical SemVer")
        cls = CLASS.get(m.get("kind"))
        if not cls: errs.append("unknown kind")
        if m.get("signing_class") != cls: errs.append("signing_class != class of kind")
        if cls == "native":
            if m.get("module_abi") != 1: errs.append("native needs module_abi 1")
            if m.get("entry") not in [f["path"] for f in m.get("files", [])]: errs.append("entry not in files")
            if "any" in m.get("platforms", []): errs.append("native cannot be platform any")
        else:
            if "module_abi" in m or "entry" in m: errs.append("module_abi/entry forbidden for non-native")
            if any(f["path"].lower().endswith(EXEC) for f in m.get("files", [])): errs.append("executable in data-only package")
        ca = m.get("core_api", {})
        if not (1 <= ca.get("min", 0) <= ca.get("max", 0)): errs.append("core_api")
        paths = [f["path"] for f in m.get("files", [])]
        if len({p.lower() for p in paths}) != len(paths): errs.append("case-insensitive duplicate paths")
        if any(p.startswith("/") or "\\" in p or ".." in p.split("/") or p.endswith("/") for p in paths): errs.append("unsafe path")
        if sum(f["bytes"] for f in m.get("files", [])) != m["archive"]["unpacked_bytes"]: errs.append("unpacked_bytes != sum(files)")
        for dep in m.get("dependencies", []):
            if dep.get("id") == m.get("id"): errs.append("self dependency")
            elif not SEMVER.match(dep.get("version", "")): errs.append(f"dependency {dep.get('id')} version not strict")
            elif f"{dep.get('id')}@{dep.get('version')}" not in seen: errs.append(f"unresolved dependency {dep.get('id')}@{dep.get('version')}")
        sig = json.loads((dist / (mf.name + ".sig")).read_text(encoding="utf-8"))
        if sig.get("alg") != "ed25519" or not sig.get("key_id", "").startswith("test-") or not verify(pk, b"blueberry.package-manifest.v1\n" + mb, bytes.fromhex(sig["sig"])):
            errs.append("test signature invalid")
        if verify(pk, b"blueberry.package-catalog.v1\n" + mb, bytes.fromhex(sig["sig"])): errs.append("signature replayable across domains")
        zb = (dist / m["archive"]["url"]).read_bytes()
        if hashlib.sha256(zb).hexdigest() != m["archive"]["sha256"] or len(zb) != m["archive"]["bytes"]: errs.append("archive hash/bytes")
        dest = root / m["id"] / m["version"]
        if dest.exists():   # immutable versions: an installed id@version must equal this inventory exactly, never be overwritten
            have = sorted(str(f.relative_to(dest)).replace("\\", "/") for f in dest.rglob("*") if f.is_file())
            same = have == sorted(paths) and all(hashlib.sha256((dest / f["path"]).read_bytes()).hexdigest() == f["sha256"] for f in m["files"])
            if not same: errs.append(f"{m['id']}@{m['version']} already installed with different content (versions are immutable)")
        if errs:
            ok = False; fails += 1
            rows.append({"package": f"{m['id']}@{m['version']}", "class": cls, "ok": ok, "errors": errs})
            print(f"FAIL {m['id']}@{m['version']} ({cls}) {'; '.join(errs)}")
            continue
        with zipfile.ZipFile(dist / m["archive"]["url"]) as z:
            names = sorted(z.namelist())
            if names != sorted(paths): errs.append("archive entries != inventory")
            total, blobs = 0, []
            for f in m["files"]:
                b = z.read(f["path"]); total += len(b)
                if hashlib.sha256(b).hexdigest() != f["sha256"] or len(b) != f["bytes"]: errs.append(f"file hash {f['path']}")
                blobs.append((f["path"], b))
            if total != m["archive"]["unpacked_bytes"]: errs.append("extracted bytes != unpacked_bytes")
            if not errs:   # write only after every entry verified
                for path, b in blobs:
                    out = dest / path; out.parent.mkdir(parents=True, exist_ok=True); out.write_bytes(b)
        ok = not errs; fails += not ok
        rows.append({"package": f"{m['id']}@{m['version']}", "class": cls, "ok": ok, "errors": errs})
        print(f"{'PASS' if ok else 'FAIL'} {m['id']}@{m['version']} ({cls}) {'; '.join(errs)}")
    if "--expect-identity" in opts:
        exp = json.loads(pathlib.Path(opts["--expect-identity"]).read_text(encoding="utf-8"))
        for r in exp["packages"]:
            key = f"{r['id']}@{r['version']}"; got = next((e for e in entries if f"{e[3]['id']}@{e[3]['version']}" == key), None)
            ok = got is not None and hashlib.sha256(got[2]).hexdigest() == r["manifest_sha256"] and got[3]["archive"]["sha256"] == r["archive_sha256"]
            fails += not ok
            rows.append({"package": key, "class": "identity", "ok": ok, "errors": [] if ok else ["differs from the canonical identity"]})
            print(f"{'PASS' if ok else 'FAIL'} identity {key} manifest {r['manifest_sha256'][:12]} archive {r['archive_sha256'][:12]}")
    print(f"SUMMARY check_packages pass={len(rows) - fails} fail={fails}")
    if report:
        pathlib.Path(report).write_text(json.dumps({"rows": rows, "failed": fails}, indent=1), encoding="utf-8")
    return 1 if fails or not rows else 0


if __name__ == "__main__":
    sys.exit(main())
