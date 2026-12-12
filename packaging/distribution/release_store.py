#!/usr/bin/env python3
"""PH09-PKG-I02: same-repository Draft Release package store (owner decision D-ARC, 2026-12-12).

One DRAFT release per immutable package identity, tag name `pkg/<package-id>/v<version>` (a draft creates no git tag).
Assets: the exact accepted archive, the original manifest and signature, SHA256SUMS.txt and PROVENANCE.json
(deterministic, so a rerun produces identical bytes). Releases are never published, never marked latest or
pre-release, and never carry model weights.

  python3 release_store.py upload  --cache-dir ART [--only ID@VER ...]   # idempotent; never replaces an asset
  python3 release_store.py recover --package ID@VER --dest DIR           # by release/asset id, digest-verified
  python3 release_store.py access-check --expect hidden|visible --as LABEL
  python3 release_store.py verify-all                                    # authenticated re-download of every asset

Credentials: GH_TOKEN with push access (owner) for upload/recover/verify-all. Without GH_TOKEN requests are anonymous.
Signed asset download URLs (302 Location) are followed internally and never printed.
"""
import argparse, hashlib, io, json, os, sys, urllib.error, urllib.parse, urllib.request, zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
REPO_ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
INVENTORY = os.path.join(HERE, "package-inventory.v1.json")
RELEASES = os.environ.get("BB_RELEASE_STORE") or os.path.join(HERE, "releases.v1.json")
REPO = os.environ.get("GITHUB_REPOSITORY", "hassan-anari/Blueberry")
API = f"https://api.github.com/repos/{REPO}"
WEIGHT_EXT = (".onnx", ".safetensors", ".bin", ".pt", ".gguf", ".tzf", ".ort")
COMPAT_KEYS = ("kind", "signing_class", "license", "platforms", "core_api", "module_abi", "requires", "depends",
               "dependencies", "provides", "engine", "compat", "capabilities")
# Engineering fixtures/evidence that are not packages but must not depend on Actions retention (C).
EXTRA = [
    {"tag": "fixture/bb.director.gpu.r3d-test-doubles/r1", "id": "bb.director.gpu.r3d test doubles", "version": "r1",
     "kind": "fixture", "source": ("16429669848", "director-gpu-packages"),
     "members": ["gpu/bb.director.gpu.r3d-0.7.1-test.1.zip", "gpu/bb.director.gpu.r3d-0.7.1-test.1.manifest.json",
                 "gpu/bb.director.gpu.r3d-0.7.1-test.1.manifest.json.sig", "gpu/packages.json", "gpu/SHA256SUMS.txt",
                 "fake/bb.director.gpu.r3d-0.7.0.zip", "fake/bb.director.gpu.r3d-0.7.0.manifest.json",
                 "fake/bb.director.gpu.r3d-0.7.0.manifest.json.sig", "fake/bb.director.gpu.r3d-0.7.1-test.1.zip",
                 "fake/bb.director.gpu.r3d-0.7.1-test.1.manifest.json", "fake/bb.director.gpu.r3d-0.7.1-test.1.manifest.json.sig",
                 "fake/packages.json", "fake/SHA256SUMS.txt"],
     "note": "TEST IDENTITIES, never for use: the 0.7.1-test.1 refusal identity and the fake runtime doubles (FAKE_SUMS) "
             "read by the Director reuse gate. Copied byte-for-byte from artifact 16429669848 (run 48598081727)."},
    {"tag": "fixture/director-combined-index/v0.8.2", "id": "Director 0.8.2 combined-kit index", "version": "0.8.2",
     "kind": "fixture", "source": ("16514246940", "director-combined-packages-0.8.2"),
     "members": ["packages.json", "SHA256SUMS.txt"],
     "note": "The combined index (packages.json) and its SHA256SUMS.txt from the designated Director 0.8.2 producing run "
             "48769611455 (artifact 16514246940), byte-identical. The package bytes they list are in the pkg/bb.director/v0.8.2, "
             "pkg/bb.materials.core/v1.0.1 and pkg/bb.assets.interior/v1.0.1 drafts."},
    {"tag": "evidence/semantic-fp32-measurement/run48616018911", "id": "Semantic FP32 measurement evidence",
     "version": "run48616018911", "kind": "evidence", "source": ("16437793813", None), "whole": "semantic-model-fp32.artifact-16437793813.zip",
     "note": "Text/JSON evidence of the only real Windows FP32 inference measurement (#105). The original artifact zip, "
             "byte-identical. No weights, no binaries, no new inference claim. The measured binaries are unrecoverable."},
]


def sha(b):
    return hashlib.sha256(b).hexdigest()


class _NoRedirect(urllib.request.HTTPRedirectHandler):
    def redirect_request(self, *a, **k):
        return None


def _hdr(accept="application/vnd.github+json"):
    h = {"Accept": accept, "X-GitHub-Api-Version": "2022-11-28", "User-Agent": "bb-release-store"}
    if os.environ.get("GH_TOKEN"):
        h["Authorization"] = f"Bearer {os.environ['GH_TOKEN']}"
    return h


def api(method, url, body=None, accept="application/vnd.github+json", ctype=None, ok=(200, 201)):
    data = None
    h = _hdr(accept)
    if body is not None:
        data = body if isinstance(body, bytes) else json.dumps(body).encode()
        h["Content-Type"] = ctype or "application/json"
    req = urllib.request.Request(url if url.startswith("http") else API + url, data=data, method=method, headers=h)
    try:
        with urllib.request.urlopen(req) as r:
            raw = r.read()
            return r.status, (json.loads(raw) if raw and "json" in (r.headers.get("Content-Type") or "") else raw)
    except urllib.error.HTTPError as e:
        if e.code in (403, 429) and e.headers.get("X-RateLimit-Remaining") == "0":
            return 429, None   # rate limited: inconclusive, never counted as "denied"
        return e.code, None


def asset_bytes(asset_id):
    """GET the asset binary; follow the signed redirect without printing it. Returns (status, bytes)."""
    req = urllib.request.Request(f"{API}/releases/assets/{asset_id}", headers=_hdr("application/octet-stream"))
    try:
        r = urllib.request.build_opener(_NoRedirect).open(req)
        return r.status, r.read()
    except urllib.error.HTTPError as e:
        if e.code in (403, 429) and e.headers.get("X-RateLimit-Remaining") == "0":
            return 429, None
        if e.code not in (301, 302, 307):
            return e.code, None
        loc = e.headers["Location"]
    with urllib.request.urlopen(urllib.request.Request(loc, headers={"User-Agent": "bb-release-store"})) as r:
        return r.status, r.read()


# ---------------------------------------------------------------- local accepted bytes (from the inventory)
def _read_chain(cache, aid, path):
    data = open(os.path.join(cache, f"{aid}.zip"), "rb").read()
    for p in path:
        data = zipfile.ZipFile(io.BytesIO(data)).read(p)
    return data


def accepted_files(entry, cache):
    """Return {name: bytes} for the package's files, from the first inventory location whose digests all match."""
    errs = []
    for loc in entry["locations"]:
        if not os.path.exists(os.path.join(cache, f"{loc['artifact_id']}.zip")):
            continue
        try:
            outer = open(os.path.join(cache, f"{loc['artifact_id']}.zip"), "rb").read()
            if sha(outer) != loc["artifact_sha256"]:
                errs.append(f"{loc['artifact_id']}: outer digest"); continue
            out = {}
            for f in entry["files"]:
                path = list(loc["path"][:-1]) + [os.path.join(os.path.dirname(loc["path"][-1]), f["name"]).replace("\\", "/").lstrip("./")]
                b = _read_chain(cache, loc["artifact_id"], path)
                if sha(b) != f["sha256"]:
                    raise ValueError(f"{f['name']} digest")
                out[f["name"]] = b
            return out, loc
        except (KeyError, ValueError) as e:
            errs.append(f"{loc['artifact_id']}: {e}")
    raise SystemExit(f"{entry['id']} {entry['version']}: no verified local source ({errs})")


def manifest_compat(mbytes):
    m = json.loads(mbytes)
    return {k: m[k] for k in COMPAT_KEYS if k in m}


def build_package_assets(entry, cache):
    files, loc = accepted_files(entry, cache)
    arch = [f for f in entry["files"] if f["name"].endswith(".zip")][0]
    z = zipfile.ZipFile(io.BytesIO(files[arch["name"]]))
    if any(n.lower().endswith(WEIGHT_EXT) for n in z.namelist()):
        raise SystemExit(f"{entry['id']}: weight-like member; refusing")
    installed = sum(i.file_size for i in z.infolist())
    man = [n for n in files if n.endswith(".manifest.json")]
    prov = {
        "schema": "blueberry.package-release-provenance.v1",
        "package": entry["id"], "version": entry["version"], "class": entry.get("class"),
        "files": [{"name": f["name"], "sha256": f["sha256"], "bytes": f["bytes"]} for f in entry["files"]],
        "entry": entry.get("entry"), "source_sha": entry.get("source_sha"), "producing_run": entry.get("producing_run"),
        "transferred_from": {k: loc[k] for k in ("artifact_id", "artifact_name", "artifact_sha256", "run_id") if k in loc},
        "download_bytes": sum(f["bytes"] for f in entry["files"]), "installed_bytes": installed,
        "compatibility": manifest_compat(files[man[0]]) if man else {},
        "trust": entry.get("trust"), "license_declared": entry.get("license_declared"),
        "distribution": "ENGINEERING / PERSONAL USE ONLY. Not a public release. Commercial redistribution, licensing and "
                        "codec review deferred (OWNER_DECISIONS.md D-ARC 2026-12-12); obligations in DISTRIBUTION_OBLIGATIONS.md.",
        "authority": entry.get("authority"),
    }
    assets = dict(files)
    assets["PROVENANCE.json"] = (json.dumps(prov, indent=1, sort_keys=True) + "\n").encode()
    assets["SHA256SUMS.txt"] = "".join(f"{sha(assets[n])}  {n}\n" for n in sorted(assets)).encode()
    body = (f"**ENGINEERING DRAFT, NEVER PUBLISH.** Immutable package identity `{entry['id']}` `{entry['version']}`.\n\n"
            f"- Archive `{arch['name']}` sha256 `{arch['sha256']}` ({arch['bytes']} B download, {installed} B installed)\n"
            f"- Source `{entry.get('source_sha')}`, producing run {entry.get('producing_run')}; bytes transferred unchanged from "
            f"artifact {loc['artifact_id']} (`{loc['artifact_name']}`)\n- Trust: {entry.get('trust')}\n"
            f"- Personal engineering use only; no redistribution right is granted or claimed. No model weights.\n"
            f"- Record: `packaging/distribution/package-inventory.v1.json`, `releases.v1.json` (PR #130).\n")
    return {"tag": f"pkg/{entry['id']}/v{entry['version']}", "name": f"[ENGINEERING DRAFT] {entry['id']} {entry['version']}",
            "body": body, "assets": assets}


def build_extra_assets(x, cache):
    aid, _ = x["source"]
    outer = open(os.path.join(cache, f"{aid}.zip"), "rb").read()
    assets = {}
    if x.get("whole"):
        assets[x["whole"]] = outer
    else:
        z = zipfile.ZipFile(io.BytesIO(outer))
        for m in x["members"]:
            assets[("index__" if m in ("packages.json", "SHA256SUMS.txt") else "") + m.replace("/", "__")] = z.read(m)
    prov = {"schema": "blueberry.package-release-provenance.v1", "item": x["id"], "kind": x["kind"], "note": x["note"],
            "transferred_from": {"artifact_id": int(aid), "artifact_sha256": sha(outer)},
            "files": [{"name": n, "sha256": sha(b), "bytes": len(b)} for n, b in sorted(assets.items())]}
    assets["PROVENANCE.json"] = (json.dumps(prov, indent=1, sort_keys=True) + "\n").encode()
    assets["SHA256SUMS.txt"] = "".join(f"{sha(assets[n])}  {n}\n" for n in sorted(assets)).encode()
    body = f"**ENGINEERING DRAFT, NEVER PUBLISH.** {x['kind'].upper()}: {x['id']}.\n\n{x['note']}\n\nRecord: `packaging/distribution/releases.v1.json` (PR #130).\n"
    return {"tag": x["tag"], "name": f"[ENGINEERING DRAFT] {x['kind']}: {x['id']}", "body": body, "assets": assets}


# ---------------------------------------------------------------- remote
def list_releases():
    out, page = [], 1
    while True:
        st, r = api("GET", f"/releases?per_page=100&page={page}")
        if st != 200:
            raise SystemExit(f"list releases HTTP {st}")
        out += r
        if len(r) < 100:
            return out
        page += 1


def ensure_release(spec, existing, commitish):
    rel = [r for r in existing if r["tag_name"] == spec["tag"]]
    if len(rel) > 1:
        raise SystemExit(f"{spec['tag']}: {len(rel)} releases share the tag")
    if rel:
        r = rel[0]
        if not r["draft"] or r["prerelease"]:
            raise SystemExit(f"{spec['tag']}: release {r['id']} is not a plain draft; refusing")
        return r, "existing"
    st, r = api("POST", "/releases", {"tag_name": spec["tag"], "target_commitish": commitish, "name": spec["name"],
                                      "body": spec["body"], "draft": True, "prerelease": False, "make_latest": "false"})
    if st != 201 or not r.get("draft"):
        raise SystemExit(f"{spec['tag']}: create HTTP {st}")
    return r, "created"


def upload_spec(spec, existing, commitish):
    r, how = ensure_release(spec, existing, commitish)
    st, assets = api("GET", f"/releases/{r['id']}/assets?per_page=100")
    have = {}
    for x in (assets or []):
        if x.get("state") != "uploaded":   # interrupted upload: no accepted bytes behind it; clear it and upload again
            api("DELETE", f"/releases/assets/{x['id']}", ok=(204,))
            print(f"  cleared incomplete upload {x['name']} (state {x.get('state')})")
            continue
        have[x["name"]] = x
    rec = {"tag": spec["tag"], "release_id": r["id"], "assets": {}}
    log = [f"{how:8} release {r['id']} {spec['tag']} (draft={r['draft']})"]
    for name in sorted(spec["assets"]):
        b = spec["assets"][name]
        if name in have:
            a = have[name]
            st, got = asset_bytes(a["id"])
            if st != 200 or sha(got) != sha(b):
                raise SystemExit("\n".join(log + [f"FAIL {spec['tag']}/{name}: existing asset {a['id']} differs; never replaced"]))
            log.append(f"  present  {name} asset {a['id']} sha256 {sha(b)} (re-downloaded, identical)")
        else:
            url = f"https://uploads.github.com/repos/{REPO}/releases/{r['id']}/assets?name={urllib.parse.quote(name)}"
            for attempt in range(4):
                try:
                    st, a = api("POST", url, b, ctype="application/octet-stream")
                    break
                except (urllib.error.URLError, ConnectionError, OSError) as ex:
                    print(f"  retry {name} after {type(ex).__name__}")
                    st, a = 0, None
                    st2, cur = api("GET", f"/releases/{r['id']}/assets?per_page=100")
                    for x in (cur or []):
                        if x["name"] == name and x.get("state") != "uploaded":
                            api("DELETE", f"/releases/assets/{x['id']}", ok=(204,))
                        elif x["name"] == name:
                            st, a = 201, x   # the upload completed server-side; verified by re-download below
                    if st == 201:
                        break
            if st != 201:
                raise SystemExit(f"upload {name}: HTTP {st}")
            st, got = asset_bytes(a["id"])
            if st != 200 or sha(got) != sha(b):
                raise SystemExit(f"FAIL {spec['tag']}/{name}: re-download mismatch after upload")
            log.append(f"  uploaded {name} asset {a['id']} sha256 {sha(b)} (re-downloaded, identical)")
        rec["assets"][name] = {"asset_id": a["id"], "sha256": sha(b), "bytes": len(b)}
    extra = set(have) - set(spec["assets"])
    if extra:
        raise SystemExit(f"FAIL {spec['tag']}: unexpected assets {sorted(extra)}")
    print("\n".join(log))
    return rec


def cmd_upload(a):
    inv = json.load(open(INVENTORY, encoding="utf-8"))
    specs = []
    for e in inv["packages"]:
        if not e["status"].startswith("VERIFIED-RECOVERABLE"):
            continue
        key = f"{e['id']}@{e['version']}"
        if a.only and key not in a.only:
            continue
        specs.append((key, build_package_assets(e, a.cache_dir)))
    for x in EXTRA:
        if not a.only or x["tag"] in a.only:
            specs.append((x["tag"], build_extra_assets(x, a.cache_dir)))
    existing = list_releases()
    store = json.load(open(RELEASES, encoding="utf-8")) if os.path.exists(RELEASES) else {
        "schema": "blueberry.package-release-store.v1", "repository": REPO, "storage": "same-repository GitHub Draft Releases (never published)",
        "decision": "OWNER_DECISIONS.md D-ARC (2026-12-12)", "releases": {}}
    for key, spec in specs:
        rec = upload_spec(spec, existing, a.commitish)
        old = store["releases"].get(key)
        if old and (old["release_id"] != rec["release_id"] or any(old["assets"].get(n, v) != v for n, v in rec["assets"].items())):
            raise SystemExit(f"FAIL {key}: recorded identity differs from the store; refusing to rewrite the record")
        store["releases"][key] = rec
        json.dump(store, open(RELEASES, "w", encoding="utf-8"), indent=1, sort_keys=True)
    json.dump(store, open(RELEASES, "w", encoding="utf-8"), indent=1, sort_keys=True)
    print(f"UPLOAD OK: {len(specs)} draft releases verified; record {os.path.relpath(RELEASES, REPO_ROOT)}")


def _store():
    return json.load(open(RELEASES, encoding="utf-8"))


def cmd_recover(a):
    rec = _store()["releases"].get(a.package)
    if not rec:
        raise SystemExit(f"{a.package} is not in releases.v1.json")
    inv = {f"{e['id']}@{e['version']}": e for e in json.load(open(INVENTORY, encoding="utf-8"))["packages"]}
    want = {f["name"]: f["sha256"] for f in inv[a.package]["files"]} if a.package in inv else {}
    os.makedirs(a.dest, exist_ok=True)
    names = [n for n in rec["assets"] if not a.files_only or n not in ("PROVENANCE.json", "SHA256SUMS.txt")]
    for n in names:
        v = rec["assets"][n]
        st, b = asset_bytes(v["asset_id"])
        if st != 200:
            raise SystemExit(f"{a.package}/{n}: HTTP {st} (needs a token with push access to read draft assets)")
        if sha(b) != v["sha256"] or (n in want and sha(b) != want[n]):
            raise SystemExit(f"FAIL {a.package}/{n}: digest {sha(b)} != release record / inventory")
        out = n.replace("__", "/") if a.unflatten else n
        os.makedirs(os.path.dirname(os.path.join(a.dest, out)) or a.dest, exist_ok=True)
        open(os.path.join(a.dest, out), "wb").write(b)
        print(f"recovered {a.package} {n} asset {v['asset_id']} sha256 {sha(b)}")
    missing = set(want) - set(rec["assets"])
    if missing:
        raise SystemExit(f"FAIL {a.package}: release lacks {sorted(missing)}")
    print(f"RELEASE RECOVERY OK {a.package} (release {rec['release_id']}; no Actions artifact used)")


def cmd_verify_all(a):
    n = 0
    for key, rec in sorted(_store()["releases"].items()):
        st, r = api("GET", f"/releases/{rec['release_id']}")
        if st != 200 or not r["draft"] or r["prerelease"] or r["tag_name"] != rec["tag"]:
            raise SystemExit(f"FAIL {key}: release {rec['release_id']} HTTP {st} or not a plain draft")
        for name, v in rec["assets"].items():
            st, b = asset_bytes(v["asset_id"])
            if st != 200 or sha(b) != v["sha256"]:
                raise SystemExit(f"FAIL {key}/{name}")
            n += 1
        print(f"OK {key}: release {rec['release_id']} draft, {len(rec['assets'])} assets re-downloaded and matching")
    print(f"VERIFY-ALL OK: {len(_store()['releases'])} drafts, {n} assets")


def cmd_access_check(a):
    store = _store()
    rels = store["releases"]
    st, listed = api("GET", "/releases?per_page=100")
    listed_ids = {r["id"] for r in (listed or [])} if st == 200 else set()
    fails, lines = 0, [f"access-check as {a.as_} (expect {a.expect}); repository {REPO}; list HTTP {st}"]
    for key, rec in sorted(rels.items()):
        st_r, _ = api("GET", f"/releases/{rec['release_id']}")
        aid = next(iter(rec["assets"].values()))["asset_id"]
        if a.light:   # unauthenticated API budget is 60 requests/hour per IP
            st_t = st_m = st_r
        else:
            st_t, _ = api("GET", f"/releases/tags/{urllib.parse.quote(rec['tag'], safe='')}")
            st_m, _ = api("GET", f"/releases/assets/{aid}")
        st_b, b = asset_bytes(aid)
        in_list = rec["release_id"] in listed_ids
        if a.expect == "hidden":
            denied = (401, 403, 404)
            ok = st_r in denied and st_m in denied and st_b in denied and not in_list and st_t in denied
        else:
            ok = st_r == 200 and st_m == 200 and st_b == 200 and in_list and b is not None and sha(b) == next(iter(rec["assets"].values()))["sha256"]
        fails += not ok
        lines.append(f"{'OK  ' if ok else 'FAIL'} {key}: release={st_r} tag={st_t} asset_meta={st_m} asset_download={st_b} listed={in_list}")
    lines.append(f"ACCESS {'PASS' if not fails else 'FAIL'}: {len(rels)} drafts, {fails} failure(s)")
    print("\n".join(lines))
    sys.exit(1 if fails else 0)



def cmd_adopt(a):
    """PH09-PKG-I04: adopt an ACCEPTED package that another workstream already holds in a restricted draft of this
    repository into the canonical layout pkg/<id>/v<version>: the archive, manifest and signature are transferred
    byte-for-byte by asset id (no rebuild, no re-sign), checked against --expect digests copied from the acceptance
    record, the manifest's archive digest and every zip member's manifest digest. The source draft is never modified."""
    import zipfile, io
    pid, ver = a.package.split("@")
    st, src = api("GET", f"/releases/{a.from_release}")
    if st != 200 or not src.get("draft"):
        raise SystemExit(f"source release {a.from_release}: HTTP {st} or not a draft")
    names = [f"{pid}-{ver}.zip", f"{pid}-{ver}.manifest.json", f"{pid}-{ver}.manifest.json.sig"]
    byname = {x["name"]: x for x in src["assets"]}
    exp = dict(e.split("=", 1) for e in a.expect)
    files, prov_assets = {}, {}
    for n in names:
        x = byname[n]
        st, b = asset_bytes(x["id"])
        if st != 200 or sha(b) != exp[n] or (x.get("digest") and x["digest"] != "sha256:" + sha(b)):
            raise SystemExit(f"FAIL adopt {n}: digest does not equal the accepted identity")
        files[n] = b
        prov_assets[n] = {"source_asset_id": x["id"], "sha256": sha(b), "bytes": len(b)}
    m = json.loads(files[names[1]])
    if m["id"] != pid or m["version"] != ver or m["archive"]["sha256"] != sha(files[names[0]]):
        raise SystemExit("FAIL adopt: manifest does not bind the archive")
    z = zipfile.ZipFile(io.BytesIO(files[names[0]]))
    members = {i.filename: sha(z.read(i)) for i in z.infolist() if not i.filename.endswith("/")}
    if members != {f["path"]: f["sha256"] for f in m["files"]}:
        raise SystemExit("FAIL adopt: zip members differ from the manifest file list")
    for k, v in exp.items():
        if k.startswith("member:") and members.get(k[7:]) != v:
            raise SystemExit(f"FAIL adopt: {k} differs from the accepted identity")
    prov = {"schema": "blueberry.package-provenance.v1", "package": pid, "version": ver,
            "adopted_from": {"release_id": src["id"], "tag": src["tag_name"], "target_commitish": src["target_commitish"], "assets": prov_assets},
            "acceptance": a.acceptance, "members": members, "transfer": "byte-for-byte by asset id; no rebuild, no re-sign",
            "trust": "engineering TEST signature; not production; not activated (no D4 pinning implied)"}
    assets = dict(files)
    assets["SHA256SUMS.txt"] = "".join(f"{sha(files[n])}  {n}\n" for n in names).encode()
    assets["PROVENANCE.json"] = (json.dumps(prov, indent=1, sort_keys=True) + "\n").encode()
    spec = {"tag": f"pkg/{pid}/v{ver}", "name": f"ENGINEERING DRAFT - {pid} {ver} (restricted, never published)",
            "body": f"Restricted engineering package store (OWNER_DECISIONS D-ARC). Adopted byte-for-byte from draft {src['id']} "
                    f"({src['tag_name']}); acceptance: {a.acceptance}. TEST signature, not production, not activated. Never publish.",
            "assets": assets}
    rec = upload_spec(spec, list_releases(), a.commitish)
    rec["adopted_from_release"] = src["id"]
    store = _store(); key = f"{pid}@{ver}"
    old = store["releases"].get(key)
    if old and (old["release_id"] != rec["release_id"] or old["assets"] != rec["assets"]):
        raise SystemExit(f"FAIL {key}: recorded identity differs; refusing to rewrite")
    store["releases"][key] = rec
    json.dump(store, open(RELEASES, "w", encoding="utf-8"), indent=1, sort_keys=True)
    print(f"ADOPT OK {key}: release {rec['release_id']} ({len(rec['assets'])} assets) from draft {src['id']}")

def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sp = ap.add_subparsers(dest="cmd", required=True)
    u = sp.add_parser("upload"); u.add_argument("--cache-dir", required=True); u.add_argument("--only", action="append", default=[])
    u.add_argument("--commitish", default="phase03/integration")
    ad = sp.add_parser("adopt"); ad.add_argument("--package", required=True); ad.add_argument("--from-release", type=int, required=True)
    ad.add_argument("--expect", action="append", default=[], help="NAME=sha256 or member:PATH=sha256 from the acceptance record")
    ad.add_argument("--acceptance", required=True); ad.add_argument("--commitish", default="phase03/integration")
    r = sp.add_parser("recover"); r.add_argument("--package", required=True); r.add_argument("--dest", required=True)
    r.add_argument("--files-only", action="store_true"); r.add_argument("--unflatten", action="store_true")
    c = sp.add_parser("access-check"); c.add_argument("--expect", choices=["hidden", "visible"], required=True); c.add_argument("--as", dest="as_", default="caller")
    c.add_argument("--light", action="store_true", help="release + asset download only (anonymous rate budget)")
    sp.add_parser("verify-all")
    a = ap.parse_args()
    {"upload": cmd_upload, "adopt": cmd_adopt, "recover": cmd_recover, "access-check": cmd_access_check, "verify-all": cmd_verify_all}[a.cmd](a)


if __name__ == "__main__":
    main()
