#!/usr/bin/env python3
"""Blueberry release-engineering tooling (PH09-REL-I01). Stdlib only; deterministic outputs; no network, no signing,
no publication. Subcommands:

  bundle       assemble the core-only installer bundle + update-manifest.v1 + update payload ZIP (deterministic)
  check-core   core-only gate: fail when optional engines/models/GPU/ASR/semantic content or foreign files appear
  licenses     licence + dependency inventory (THIRD_PARTY_NOTICES, dependency lock, toolchain lock, module NOTICEs)
  compare      reproducibility: compare two trees/files byte-for-byte by SHA-256
  fixture      controlled GitHub-Releases-shaped fixture (releases.json + assets) for the in-app updater tests
  tamper       derive tampered bundle variants (integrity/manifest negative tests)
  zip          deterministic ZIP of a directory
  sha256       SHA256SUMS-style listing

Every engineering output is unsigned and labelled NOT A RELEASE."""
import argparse, fnmatch, hashlib, json, os, re, shutil, stat, sys, zipfile

FIXED_DATE = (1980, 1, 1, 0, 0, 0)
ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
INVENTORY = os.path.join(ROOT, "packaging", "release", "distribution-inventory.v1.json")


def sha256_file(p):
    h = hashlib.sha256()
    with open(p, "rb") as f:
        for b in iter(lambda: f.read(1 << 20), b""):
            h.update(b)
    return h.hexdigest()


def walk_files(top):
    out = []
    for r, ds, fs in os.walk(top):
        ds.sort()
        for f in sorted(fs):
            full = os.path.join(r, f)
            out.append(os.path.relpath(full, top).replace(os.sep, "/"))
    return sorted(out)


def det_zip(src_dir, zip_path, prefix=""):
    """Deterministic ZIP: sorted entries, fixed timestamps/attributes/creator, deflate level 9."""
    files = walk_files(src_dir)
    tmp = zip_path + ".tmp"
    with zipfile.ZipFile(tmp, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        for rel in files:
            zi = zipfile.ZipInfo((prefix + rel) if prefix else rel, FIXED_DATE)
            zi.compress_type = zipfile.ZIP_DEFLATED
            zi.create_system = 0
            zi.external_attr = 0
            with open(os.path.join(src_dir, rel), "rb") as f:
                z.writestr(zi, f.read(), compress_type=zipfile.ZIP_DEFLATED, compresslevel=9)
    os.replace(tmp, zip_path)
    return files


def semver_ok(v):
    return re.fullmatch(r"(0|[1-9]\d*)\.(0|[1-9]\d*)\.(0|[1-9]\d*)(-[0-9A-Za-z-]+(\.[0-9A-Za-z-]+)*)?", v) is not None


def manifest_dumps(m):
    return json.dumps(m, indent=2, ensure_ascii=True) + "\n"


# ---------------------------------------------------------------- bundle
def cmd_bundle(a):
    inv = json.load(open(INVENTORY))
    info = json.load(open(a.build_info))
    if not semver_ok(a.version) or "+" in a.version:
        sys.exit(f"bad version {a.version}")
    if info.get("release_version") != a.version:
        sys.exit(f"--build-info release_version {info.get('release_version')} != {a.version}")
    if a.source_sha and info.get("source_sha") != a.source_sha:
        sys.exit(f"--build-info source_sha {info.get('source_sha')} != {a.source_sha}")
    exe = ".exe" if a.platform.startswith("windows") else ""
    # PH09-REL-I02 (N6): channel and trust come from the build, never assumed. Every Phase 09 bundle is channel
    # "engineering"; a build whose product carries a test-trust library is an engineering-unified TEST-TRUST bundle and
    # is labelled so in its file name, manifest and INSTALL.txt. Nothing here is ever "stable" or "production".
    trust = info.get("trust", "engineering-unsigned")
    if info.get("dist_channel", "engineering") != "engineering" or trust not in ("engineering-unsigned", "engineering-test-trust"):
        sys.exit(f"refusing to bundle channel={info.get('dist_channel')} trust={trust}: Phase 09 produces engineering bundles only")
    name = f"Blueberry-{a.version}-{a.platform}"
    out = os.path.abspath(a.out)
    bdir = os.path.join(out, name)
    if os.path.exists(bdir):
        shutil.rmtree(bdir)
    pay = os.path.join(bdir, "payload")
    os.makedirs(os.path.join(pay, "licenses"))
    for f in ("blueberry" + exe, "blueberry-launcher" + exe, "BUILD_CONFIG.txt"):
        shutil.copy(os.path.join(a.stage, f), os.path.join(pay, f))
    for f in sorted(os.listdir(os.path.join(a.stage, "licenses"))):
        shutil.copyfile(os.path.join(a.stage, "licenses", f), os.path.join(pay, "licenses", f))
    shutil.copy(a.setup, os.path.join(bdir, "blueberry-setup" + exe))
    files = []
    for rel in walk_files(pay):
        p = os.path.join(pay, rel)
        files.append({"path": rel, "sha256": sha256_file(p), "bytes": os.path.getsize(p)})
    unpacked = sum(f["bytes"] for f in files)
    # update payload ZIP (the in-app update asset): exactly the payload tree, deterministic
    zname = f"Blueberry-core-{a.platform}-{a.version}.zip"
    zpath = os.path.join(out, zname)
    det_zip(pay, zpath)
    m = {
        "schema": 1, "product": "blueberry-core", "version": a.version, "platform": a.platform, "channel": "engineering",
        "core_api": int(info["core_api"]), "entry": "blueberry" + exe, "data_migration": False, "registry_format": 3,
        "payload": {"name": zname, "sha256": sha256_file(zpath), "bytes": os.path.getsize(zpath), "unpacked_bytes": unpacked},
        "files": files,
        "build_id": info["build_id"], "source_sha": info["source_sha"], "core_version": info["core_version"],
        "contract_version": info["contract_version"], "module_abi": int(info["module_abi"]),
        "signing": "unsigned-engineering", "trust": trust, "release": False, "production": False,
        "coordination": "install.lock/1",   # PH09-REL-INT01: this build takes <prefix>/install.lock (launcher, setup, updater)
        "label": ("ENGINEERING-UNIFIED TEST-TRUST BUILD - not production, not a stable release" if trust == "engineering-test-trust"
                  else "ENGINEERING BUILD - unsigned, not production, not a stable release"),
    }
    with open(os.path.join(bdir, "release-manifest.json"), "w", newline="\n") as f:
        f.write(manifest_dumps(m))
    with open(os.path.join(bdir, "INSTALL.txt"), "w", newline="\r\n") as f:
        f.write(INSTALL_TXT.format(version=a.version, platform=a.platform, build=info["build_id"], source=info["source_sha"],
                                   label=m["label"], trust=trust))
        if trust == "engineering-test-trust":
            f.write(ACQUIRE_TXT)
    dzip = os.path.join(out, f"{name}-{'eng-testtrust' if trust == 'engineering-test-trust' else 'eng'}-setup.zip")
    det_zip(bdir, dzip, prefix=name + "/")
    print(json.dumps({"bundle_dir": bdir, "deliverable_zip": dzip, "deliverable_sha256": sha256_file(dzip),
                      "update_payload_zip": zpath, "update_payload_sha256": m["payload"]["sha256"],
                      "files": len(files), "unpacked_bytes": unpacked}, indent=2))


INSTALL_TXT = """Blueberry {version} ({platform}) - ENGINEERING BUILD, NOT A RELEASE, UNSIGNED
{label}
channel engineering, trust {trust}, build {build}, source {source}

Install (per user, no administrator rights):
  blueberry-setup.exe install
    -> %LOCALAPPDATA%\\Programs\\Blueberry ; start Blueberry with blueberry-launcher.exe there.
  The bundle is verified before anything is written: release-manifest.json (update-manifest v1),
  SHA-256 and exact file inventory of payload\\. A changed, missing or extra file stops the install.

Upgrade: run the newer bundle's blueberry-setup.exe install. The new version starts as a trial and becomes current
  after a healthy start; otherwise the launcher returns to the previous version automatically.
Rollback: "%LOCALAPPDATA%\\Programs\\Blueberry\\blueberry-setup.exe" rollback   (retained previous version)
Recover after an interruption: ... blueberry-setup.exe recover   (or simply run install again)
Status: ... blueberry-setup.exe status
Uninstall: Settings > Apps > Blueberry, or ... blueberry-setup.exe uninstall
  Program files are removed; your data in %LOCALAPPDATA%\\Blueberry is KEPT.
  To delete your data as well: blueberry-setup.exe uninstall --remove-user-data

Essential media is installed by Blueberry itself (Settings > Packages & resources > Essential media, or
"blueberry-setup.exe install --download-essentials"). Optional modules (transcription, subtitles, semantic, Director/GPU,
models) are not included; Blueberry offers them on demand. Licences: payload\\licenses\\. Version: blueberry.exe --version / --build-info.
"""


# PRV-R03: the unified (test-trust) bundle names the IN-APP acquisition; developer tooling is no longer the user path
ACQUIRE_TXT = r"""
PACKAGES (PRV-R03): everything is installed from inside Blueberry - no GitHub account, token, Git, gh, Python or
PowerShell is needed.
  Essential media (video/audio import, inspection, preview; runtime.ffmpeg-min 8.1.4-bb.4 + module.media 1.1.1,
  about 8 MB download, 20 MB installed):
    Settings > Packages & resources > Essential media > Download and install      (anonymous HTTPS, public index)
    or, with verified package files you already have:  ... > Install from a folder  (any folder holding them)
    or at install time:  blueberry-setup.exe install --download-essentials
                         blueberry-setup.exe install --essentials <folder>
    repair later:        blueberry-setup.exe provision --essentials <folder>   (or the Verify / Download buttons)
  Optional extensions (Subtitle renderer + templates + fonts, speech recognition engine, Director) are downloaded
  only when you choose them on the same card. Language models are prepared separately (R09).
  Only the exact accepted package identities compiled into this build are installed; every file is verified by the
  package manager (signature, archive, inventory). Engineering TEST signatures; production signing is deferred.
  A package whose public distribution is still on hold (see PR #142) installs from a local folder only.
"""


# ---------------------------------------------------------------- core-only gate
def cmd_check_core(a):
    inv = json.load(open(INVENTORY))
    gate = inv["core_exclusion_gate"]
    pats = [p.lower() for p in gate["forbidden_name_patterns"]]
    allowed_payload = [x["path"].replace(".exe", "") for x in inv["core"]["payload_allowed"]]
    root = os.path.abspath(a.bundle)
    problems = []
    names = []
    for r, ds, fs in os.walk(root):
        for d in ds:
            names.append((os.path.relpath(os.path.join(r, d), root).replace(os.sep, "/"), True))
        for f in fs:
            names.append((os.path.relpath(os.path.join(r, f), root).replace(os.sep, "/"), False))
    payload_files = 0
    for rel, is_dir in sorted(names):
        base = rel.rsplit("/", 1)[-1].lower()
        for p in pats:
            if fnmatch.fnmatch(base, p):
                problems.append(f"forbidden in core: {rel} (pattern {p})")
                break
        if not is_dir and rel.startswith("payload/"):
            payload_files += 1
            prel = rel[len("payload/"):]
            stem = prel[:-4] if prel.lower().endswith(".exe") else prel
            if not any(stem == ap or (ap.endswith("/*") and stem.startswith(ap[:-1]) and "/" not in stem[len(ap) - 1:]) for ap in allowed_payload):
                problems.append(f"not in the core payload inventory: {rel}")
        if not is_dir and "/" not in rel and rel not in [x.rstrip("/") for x in inv["core"]["bundle_top_level"]] + ["blueberry-setup"]:
            problems.append(f"unexpected top-level bundle file: {rel}")
    if payload_files > gate["max_payload_files"]:
        problems.append(f"payload has {payload_files} files (> {gate['max_payload_files']})")
    # PRV-R03 (PRV-005): the gate distinguishes ESSENTIAL packages (provisioned by the product at install/first use, never
    # inside the bundle bytes) from OPTIONAL heavy extensions (explicit user choice). Both stay out of the bundle; an
    # essential or optional package file found in the bundle is a failure either way.
    pset = json.load(open(os.path.join(ROOT, "packaging", "distribution", "provisioning-set.v1.json"), encoding="utf-8"))
    pkg_names = {f"{p['id']}-{p['version']}".lower() for p in pset["packages"]}
    for rel, is_dir in names:
        base = rel.rsplit("/", 1)[-1].lower()
        if any(base.startswith(n + ".") for n in pkg_names):
            problems.append(f"package file inside the installer bundle: {rel} (essential packages are provisioned, not bundled)")
    report = {"bundle": root, "payload_files": payload_files, "problems": problems,
              "verdict": "PASS" if not problems else "FAIL", "optional_modules_excluded": [m["id"] for m in inv["optional_modules"]],
              "essential_provisioned": [f"{p['id']}@{p['version']}" for p in pset["packages"] if p["essential"]],
              "optional_on_demand": [f"{p['id']}@{p['version']}" for p in pset["packages"] if not p["essential"]],
              "essential_route": "blueberry --provision (setup --essentials/--download-essentials, Packages > Essential media)"}
    if a.report:
        json.dump(report, open(a.report, "w"), indent=2)
    print(json.dumps(report, indent=2))
    sys.exit(0 if not problems else 1)


# ---------------------------------------------------------------- licence + dependency inventory
def cmd_licenses(a):
    notices = open(os.path.join(ROOT, "THIRD_PARTY_NOTICES.md"), encoding="utf-8").read()
    rows = []
    for line in notices.splitlines():
        if line.startswith("| ") and not line.startswith("| Component") and not line.startswith("|---"):
            cells = [c.strip() for c in line.strip().strip("|").split("|")]
            if len(cells) >= 5:
                files = re.findall(r"`([^`]+\.(?:txt|md|tsv))`", cells[4])
                rows.append({"component": cells[0], "version": cells[1], "license": cells[2], "linked_when": cells[3], "license_files": files})
    lock = open(os.path.join(ROOT, "cmake", "BBDepsLock.cmake"), encoding="utf-8").read()
    pins = {}
    for k, v in re.findall(r"set\((BB_[A-Z0-9_]+_(?:URL|SHA256|COMMIT|REPO))\s+\"?([^\s\")]+)", lock):
        pins[k] = v
    lic_dir = os.path.join(a.payload, "licenses") if a.payload else None
    missing = []
    if lic_dir:
        present = set(os.listdir(lic_dir))
        for r in rows:
            for f in r["license_files"]:
                if f.startswith("LICENSE") or f.endswith(".tsv") or f.endswith(".lock.txt"):
                    r.setdefault("present_in_payload", {})[f] = f in present
                    if f not in present:
                        missing.append(f"{r['component']}: {f}")
        if "THIRD_PARTY_NOTICES.md" not in present:
            missing.append("THIRD_PARTY_NOTICES.md")
    modules = []
    for dirpath in ("engines/asr/packaging", "engines/media/packaging", "engines/media/packaging/licenses", "engines/semantic/packaging",
                    "engines/subtitle", "engines/subtitle/packaging", "engines/director/licenses"):
        d = os.path.join(ROOT, dirpath)
        if not os.path.isdir(d):
            continue
        for f in sorted(os.listdir(d)):
            p = os.path.join(d, f)
            if os.path.isfile(p) and (re.match(r"(NOTICE|LICENSE|COPYING|.*\.lock\.json$|engine_manifest\.json$)", f, re.I) or dirpath.endswith("/licenses")):
                ent = {"file": f"{dirpath}/{f}", "sha256": sha256_file(p)}
                if f == "engine_manifest.json":
                    em = json.load(open(p))
                    ent.update({"module_id": em.get("module_id"), "version": em.get("version"), "license": em.get("license")})
                if f == "models.lock.json":
                    ml = json.load(open(p))
                    ent["engine"] = ml.get("engine")
                    ent["models"] = [{"package_id": x.get("package_id"), "license_declared": x.get("license_declared")} for x in ml.get("packs", [])]
                modules.append(ent)
    tc = os.path.join(ROOT, "tools", "ci", "msys2-ucrt64.lock")
    out = {
        "schema": "blueberry.license-inventory.v1", "status": "engineering inventory; distribution licence PH02-DEC-007 and G11 rights review OPEN",
        "core_components": rows, "dependency_pins": pins,
        "toolchain_lock": {"file": "tools/ci/msys2-ucrt64.lock", "sha256": sha256_file(tc) if os.path.exists(tc) else None},
        "optional_module_notices_not_in_core": modules,
        "payload_license_check": {"missing": missing, "verdict": "PASS" if not missing else "FAIL"} if lic_dir else "NOT RUN (no --payload)",
    }
    json.dump(out, open(a.out, "w"), indent=2)
    if a.md:
        with open(a.md, "w", encoding="utf-8") as f:
            f.write("# Licence and dependency inventory (engineering, generated)\n\n")
            f.write("Distribution licence (PH02-DEC-007) and rights review (G11) remain OPEN; this is not a legal approval.\n\n")
            f.write("## Core (in the installer)\n\n| Component | Version | Licence | Licence files |\n|---|---|---|---|\n")
            for r in rows:
                f.write(f"| {r['component']} | {r['version']} | {r['license']} | {', '.join(r['license_files']) or '-'} |\n")
            f.write("\n## Dependency pins (cmake/BBDepsLock.cmake)\n\n")
            for k in sorted(pins):
                f.write(f"- `{k}` = `{pins[k]}`\n")
            f.write("\n## Optional modules (NOT in the core installer)\n\n")
            for m in modules:
                f.write(f"- `{m['file']}`" + (f" — {m.get('module_id')} {m.get('version')} ({m.get('license')})" if m.get("module_id") else "") + "\n")
            f.write(f"\nPayload licence check: {out['payload_license_check'] if isinstance(out['payload_license_check'], str) else out['payload_license_check']['verdict']}\n")
    print(json.dumps({"components": len(rows), "pins": len(pins), "module_notices": len(modules), "missing": missing}, indent=2))
    sys.exit(1 if missing else 0)


# ---------------------------------------------------------------- reproducibility
def tree_hashes(p):
    if os.path.isfile(p):
        return {os.path.basename(p): sha256_file(p)}
    return {rel: sha256_file(os.path.join(p, rel)) for rel in walk_files(p)}


def cmd_compare(a):
    x, y = tree_hashes(a.a), tree_hashes(a.b)
    keys = sorted(set(x) | set(y))
    rows = [{"path": k, "a": x.get(k), "b": y.get(k), "identical": x.get(k) == y.get(k) and x.get(k) is not None} for k in keys]
    diff = [r["path"] for r in rows if not r["identical"]]
    rep = {"a": a.a, "b": a.b, "files": len(rows), "different": diff, "verdict": "REPRODUCIBLE" if not diff else "DIFFERENT", "entries": rows}
    if a.report:
        json.dump(rep, open(a.report, "w"), indent=2)
    print(json.dumps({k: rep[k] for k in ("files", "different", "verdict")}, indent=2))
    sys.exit(0 if not diff else 1)


# ---------------------------------------------------------------- GitHub-shaped release fixture (controlled, no publication)
FX_URL = "http://127.0.0.1/repo"


def cmd_fixture(a):
    out = os.path.abspath(a.out)
    os.makedirs(out, exist_ok=True)
    releases = []
    for bdir, zpath in zip(a.bundle, a.payload_zip):
        m = json.load(open(os.path.join(bdir, "release-manifest.json")))
        ver, plat = m["version"], m["platform"]
        mname = f"blueberry-update-{plat}.json"
        vdir = os.path.join(out, f"v{ver}")
        os.makedirs(vdir, exist_ok=True)
        shutil.copyfile(os.path.join(bdir, "release-manifest.json"), os.path.join(vdir, mname))
        shutil.copyfile(zpath, os.path.join(vdir, os.path.basename(zpath)))
        if sha256_file(os.path.join(vdir, os.path.basename(zpath))) != m["payload"]["sha256"]:
            sys.exit("payload zip does not match its manifest")
        # GitHub REST "list releases" item shape (subset the updater reads); URLs are the loopback fixture host
        releases.append({
            "tag_name": f"v{ver}", "name": f"Blueberry {ver} (ENGINEERING TEST-TRUST FIXTURE - not a production or stable release)", "draft": False, "prerelease": False,
            "body": f"CONTROLLED ENGINEERING TEST-TRUST FIXTURE - not published, not production, not stable; channel {m.get('channel')}. build {m.get('build_id')} source {m.get('source_sha')}",
            "assets": [
                {"name": mname, "browser_download_url": f"{FX_URL}/v{ver}/{mname}", "size": os.path.getsize(os.path.join(vdir, mname))},
                {"name": mname + ".sig", "browser_download_url": f"{FX_URL}/v{ver}/{mname}.sig", "size": 0},
                {"name": os.path.basename(zpath), "browser_download_url": f"{FX_URL}/v{ver}/{os.path.basename(zpath)}", "size": m["payload"]["bytes"]},
            ],
        })
    releases.sort(key=lambda r: [int(x) for x in r["tag_name"][1:].split("-")[0].split(".")], reverse=True)
    # junk a stable-channel client must ignore (draft, pre-release, non-SemVer tags)
    releases += [{"tag_name": "v99.0.0", "draft": True, "prerelease": False, "assets": []},
                 {"tag_name": "v98.0.0-rc.1", "draft": False, "prerelease": True, "assets": []},
                 {"tag_name": "latest", "draft": False, "prerelease": False, "assets": []}]
    with open(os.path.join(out, "releases.json"), "w", newline="\n") as f:
        f.write(json.dumps(releases, indent=2) + "\n")
    print(json.dumps({"fixture": out, "releases": [r["tag_name"] for r in releases]}, indent=2))


# ---------------------------------------------------------------- tamper variants
def cmd_tamper(a):
    src = os.path.abspath(a.bundle)
    out = os.path.abspath(a.out)
    os.makedirs(out, exist_ok=True)
    plan = {}

    def variant(name, fn, expect):
        d = os.path.join(out, name)
        if os.path.exists(d):
            shutil.rmtree(d)
        shutil.copytree(src, d)
        fn(d)
        plan[name] = expect

    def flip(d, rel):
        p = os.path.join(d, rel)
        b = bytearray(open(p, "rb").read())
        b[len(b) // 2] ^= 0x5A
        open(p, "wb").write(bytes(b))

    def edit_manifest(d, f):
        p = os.path.join(d, "release-manifest.json")
        m = json.load(open(p))
        f(m)
        open(p, "w").write(json.dumps(m, indent=2))

    exe = ".exe" if os.path.exists(os.path.join(src, "payload", "blueberry.exe")) else ""
    variant("payload-byte-flip", lambda d: flip(d, f"payload/blueberry{exe}"), 3)
    variant("payload-extra-file", lambda d: open(os.path.join(d, "payload", "extra.dll"), "wb").write(b"MZ"), 3)
    variant("payload-missing-file", lambda d: os.remove(os.path.join(d, "payload", "BUILD_CONFIG.txt")), 3)
    variant("payload-license-edited", lambda d: open(os.path.join(d, "payload", "licenses", "THIRD_PARTY_NOTICES.md"), "a").write("x"), 3)
    variant("manifest-hash-edited", lambda d: edit_manifest(d, lambda m: m["files"][0].update(sha256="0" * 64)), 3)
    variant("manifest-size-edited", lambda d: edit_manifest(d, lambda m: m["files"][0].update(bytes=m["files"][0]["bytes"] + 1)), 3)
    variant("manifest-wrong-product", lambda d: edit_manifest(d, lambda m: m.update(product="evil-core")), 3)
    variant("manifest-bad-version", lambda d: edit_manifest(d, lambda m: m.update(version="v1.0")), 3)
    variant("manifest-traversal", lambda d: edit_manifest(d, lambda m: m["files"].append({"path": "../evil.exe", "sha256": "0" * 64, "bytes": 0})), 3)
    variant("manifest-absolute-path", lambda d: edit_manifest(d, lambda m: m["files"].append({"path": "C:/evil.exe", "sha256": "0" * 64, "bytes": 0})), 3)
    variant("manifest-entry-wrong", lambda d: edit_manifest(d, lambda m: m.update(entry="evil.exe")), 3)
    variant("manifest-not-json", lambda d: open(os.path.join(d, "release-manifest.json"), "w").write("{not json"), 3)
    variant("manifest-duplicate-key", lambda d: open(os.path.join(d, "release-manifest.json"), "w").write(
        open(os.path.join(src, "release-manifest.json")).read().replace('"schema": 1,', '"schema": 1, "schema": 1,', 1)), 3)
    variant("manifest-prerelease-channel", lambda d: edit_manifest(d, lambda m: m.update(channel="beta")), 3)
    # PH09-REL-I02 trust boundary: an engineering setup never accepts a bundle that claims the stable channel
    variant("manifest-stable-channel", lambda d: edit_manifest(d, lambda m: m.update(channel="stable")), 3)
    # PH09-REL-INT01 (R4): bundle trust must equal the setup's trust; a legacy build (no install.lock coordination) is refused
    variant("manifest-other-trust", lambda d: edit_manifest(d, lambda m: m.update(
        trust="engineering-test-trust" if m.get("trust") == "engineering-unsigned" else "engineering-unsigned")), 3)
    variant("manifest-unknown-trust", lambda d: edit_manifest(d, lambda m: m.update(trust="production")), 3)
    variant("manifest-no-coordination", lambda d: edit_manifest(d, lambda m: m.pop("coordination", None)), 3)
    variant("manifest-wrong-platform", lambda d: edit_manifest(d, lambda m: m.update(platform="macos-arm64")), 5)
    json.dump(plan, open(os.path.join(out, "plan.json"), "w"), indent=2)
    print(json.dumps(plan, indent=2))


def cmd_broken(a):
    """A consistent (correctly hashed) bundle whose entry cannot start: blueberry.exe replaced by the launcher binary,
    which refuses the app's arguments. Integrity passes; only the post-install health probe can catch it."""
    src, out = os.path.abspath(a.bundle), os.path.abspath(a.out)
    if os.path.exists(out):
        shutil.rmtree(out)
    shutil.copytree(src, out)
    exe = ".exe" if os.path.exists(os.path.join(out, "payload", "blueberry.exe")) else ""
    shutil.copyfile(os.path.join(out, "payload", "blueberry-launcher" + exe), os.path.join(out, "payload", "blueberry" + exe))
    mp = os.path.join(out, "release-manifest.json")
    m = json.load(open(mp))
    for f in m["files"]:
        p = os.path.join(out, "payload", f["path"])
        f["sha256"], f["bytes"] = sha256_file(p), os.path.getsize(p)
    m["payload"]["unpacked_bytes"] = sum(f["bytes"] for f in m["files"])
    m["fixture"] = "BROKEN-ENTRY negative fixture (PH09-REL-I01 tests only)"
    with open(mp, "w", newline="\n") as fh:
        fh.write(manifest_dumps(m))
    print(out)


def cmd_zip(a):
    det_zip(a.dir, a.zip, prefix=(a.prefix.rstrip("/") + "/") if a.prefix else "")
    print(sha256_file(a.zip), a.zip)


def cmd_sha256(a):
    for p in a.paths:
        if os.path.isdir(p):
            for rel in walk_files(p):
                print(f"{sha256_file(os.path.join(p, rel))}  {p.rstrip('/')}/{rel}")
        elif os.path.isfile(p):
            print(f"{sha256_file(p)}  {p}")
        else:
            print(f"MISSING  {p}")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sp = ap.add_subparsers(dest="cmd", required=True)
    b = sp.add_parser("bundle"); b.add_argument("--stage", required=True); b.add_argument("--setup", required=True)
    b.add_argument("--version", required=True); b.add_argument("--build-info", required=True); b.add_argument("--source-sha", default="")
    b.add_argument("--platform", default="windows-x64"); b.add_argument("--out", required=True); b.set_defaults(fn=cmd_bundle)
    c = sp.add_parser("check-core"); c.add_argument("bundle"); c.add_argument("--report"); c.set_defaults(fn=cmd_check_core)
    l = sp.add_parser("licenses"); l.add_argument("--payload"); l.add_argument("--out", required=True); l.add_argument("--md"); l.set_defaults(fn=cmd_licenses)
    m = sp.add_parser("compare"); m.add_argument("a"); m.add_argument("b"); m.add_argument("--report"); m.set_defaults(fn=cmd_compare)
    f = sp.add_parser("fixture"); f.add_argument("--bundle", action="append", required=True); f.add_argument("--payload-zip", action="append", required=True)
    f.add_argument("--out", required=True); f.set_defaults(fn=cmd_fixture)
    t = sp.add_parser("tamper"); t.add_argument("bundle"); t.add_argument("--out", required=True); t.set_defaults(fn=cmd_tamper)
    br = sp.add_parser("broken"); br.add_argument("bundle"); br.add_argument("--out", required=True); br.set_defaults(fn=cmd_broken)
    z = sp.add_parser("zip"); z.add_argument("dir"); z.add_argument("zip"); z.add_argument("--prefix", default=""); z.set_defaults(fn=cmd_zip)
    s = sp.add_parser("sha256"); s.add_argument("paths", nargs="+"); s.set_defaults(fn=cmd_sha256)
    a = ap.parse_args()
    a.fn(a)


if __name__ == "__main__":
    main()
