#!/usr/bin/env python3
"""PRV-R03 publisher (CI side only): publish ELIGIBLE accepted package identities as PUBLIC GitHub Release assets and
maintain the versioned public package index the app reads anonymously (owner decision #136 comment 7674350545).

  GH_TOKEN=<CI GITHUB_TOKEN, contents: write> python tools/release/publish_public_packages.py \
      --request packaging/distribution/public-publish-request.v1.json --evidence DIR [--dry-run]

Rules (fail closed, nothing partial is announced):
  * an identity is published only when packaging/distribution/public-eligibility.v1.json marks it "eligible" AND it is a
    pin of packaging/distribution/provisioning-set.v1.json (the same pins compiled into src/provision/bb_provision.c);
  * the bytes come from the existing restricted Draft Release record (releases.v1.json, release_store.asset_bytes) and
    must equal the pins (manifest, archive, signature) before anything is uploaded; nothing is rebuilt, re-signed or
    substituted; no evidence/debug artifact, no weights, no historical draft is touched;
  * one public release per identity, tag public-pkg/<id>/v<version>, marked prerelease and named as an ENGINEERING
    TEST-signed package (not a production release); assets: <id>-<ver>.manifest.json, .manifest.json.sig, the archive;
    an existing asset is kept only when its bytes are identical (re-runs are idempotent; a differing asset fails);
  * the index (tag bb-packages-index-v1, asset package-index.v1.json, schema blueberry.package_index.v1) lists every
    published identity with absolute anonymous URLs; its serial increases on every change. The index is a URL map:
    the app trusts only its compiled pins, never the index;
  * afterwards every URL is fetched ANONYMOUSLY (no Authorization header) and checked byte-for-byte: the evidence
    (URLs, HTTP status, SHA-256 - never bytes) is written to --evidence.
The token is the workflow's own scoped GITHUB_TOKEN, used in this step only; it is never written or printed and never
reaches a client."""
import argparse, hashlib, json, os, sys, time, urllib.error, urllib.parse, urllib.request

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "packaging", "distribution"))
import release_store as rs  # noqa: E402

INDEX_TAG = "bb-packages-index-v1"
INDEX_ASSET = "package-index.v1.json"
DL = f"https://github.com/{rs.REPO}/releases/download"


def sha(b):
    return hashlib.sha256(b).hexdigest()


def load(p):
    return json.load(open(os.path.join(ROOT, p), encoding="utf-8"))


def anon_get(url, tries=4):
    for i in range(tries):
        try:
            with urllib.request.urlopen(urllib.request.Request(url, headers={"User-Agent": "blueberry-anon-check"}), timeout=120) as r:
                return r.status, r.read()
        except urllib.error.HTTPError as e:
            if e.code in (403, 429, 502, 503) and i + 1 < tries:
                time.sleep(5 * (i + 1)); continue
            return e.code, None
        except urllib.error.URLError:
            if i + 1 < tries:
                time.sleep(5 * (i + 1)); continue
            return 0, None
    return 0, None


def release_by_tag(tag):
    st, r = rs.api("GET", f"/releases/tags/{urllib.parse.quote(tag, safe='')}", ok=(200,))
    return r if st == 200 else None


def ensure_public_release(tag, name, body, prerelease, dry):
    r = release_by_tag(tag)
    if r:
        if r.get("draft"):
            sys.exit(f"FAIL {tag}: exists as a draft (never converted here)")
        return r
    if dry:
        return {"id": None, "upload_url": "", "assets": [], "tag_name": tag}
    st, r = rs.api("POST", "/releases", {"tag_name": tag, "name": name, "body": body, "draft": False, "prerelease": prerelease,
                                         "target_commitish": os.environ.get("GITHUB_SHA") or "main"})
    if st not in (200, 201):
        sys.exit(f"FAIL {tag}: cannot create the public release (HTTP {st})")
    return r


def put_asset(rel, name, data, ctype, dry, replace=False):
    for a in rel.get("assets", []):
        if a["name"] == name:
            st, b = anon_get(f"{DL}/{urllib.parse.quote(rel['tag_name'], safe='/')}/{name}")
            if st == 200 and b == data:
                return "kept (identical)"
            if not replace:
                sys.exit(f"FAIL {rel['tag_name']}/{name}: a different asset is already published (immutable identity)")
            if not dry:
                rs.api("DELETE", f"/releases/assets/{a['id']}", ok=(204,))
    if dry:
        return "would upload"
    url = rel["upload_url"].split("{")[0] + "?name=" + urllib.parse.quote(name)
    st, _ = rs.api("POST", url, data, ctype=ctype)
    if st not in (200, 201):
        sys.exit(f"FAIL upload {name} (HTTP {st})")
    return "uploaded"


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--request", required=True)
    ap.add_argument("--evidence", required=True)
    ap.add_argument("--dry-run", action="store_true")
    ap.add_argument("--kits", help="directory of corresponding-source kits (make_source_kits.py); required for identities whose eligibility names a source obligation")
    a = ap.parse_args()
    if not os.environ.get("GH_TOKEN") and not a.dry_run:
        sys.exit("GH_TOKEN (the workflow's scoped token) is required on the publisher side")
    os.makedirs(a.evidence, exist_ok=True)
    req = json.load(open(a.request, encoding="utf-8"))
    elig = {f"{p['id']}@{p['version']}": p for p in load("packaging/distribution/public-eligibility.v1.json")["packages"]}
    pins = {f"{p['id']}@{p['version']}": p for p in load("packaging/distribution/provisioning-set.v1.json")["packages"]}
    store = load("packaging/distribution/releases.v1.json")["releases"]
    ev = {"schema": "blueberry.public_publish_evidence.v1", "source_sha": os.environ.get("GITHUB_SHA", ""), "dry_run": a.dry_run, "packages": []}
    published = []
    for key in req["publish"]:
        if key not in pins:
            sys.exit(f"FAIL {key}: not a pinned identity")
        if elig.get(key, {}).get("status") != "eligible":
            sys.exit(f"FAIL {key}: not eligible for public distribution ({elig.get(key, {}).get('status', 'unlisted')}: {elig.get(key, {}).get('conditions')})")
        p = pins[key]
        names = {"manifest": f"{p['id']}-{p['version']}.manifest.json", "signature": f"{p['id']}-{p['version']}.manifest.json.sig",
                 "archive": p["archive_name"]}
        want = {"manifest": p["manifest_sha256"], "signature": p["signature_sha256"], "archive": p["archive_sha256"]}
        rec = store[key]["assets"]
        blobs = {}
        for role, n in names.items():
            st, b = rs.asset_bytes(rec[n]["asset_id"])
            if st != 200 or b is None:
                sys.exit(f"FAIL {key}/{n}: restricted source unavailable (HTTP {st})")
            if sha(b) != want[role] or sha(b) != rec[n]["sha256"]:
                sys.exit(f"FAIL {key}/{n}: bytes are not the pinned identity; nothing published")
            blobs[role] = b
        if len(blobs["archive"]) != p["archive_bytes"]:
            sys.exit(f"FAIL {key}: archive size differs from the pin")
        tag = f"public-pkg/{p['id']}/v{p['version']}"
        body = (f"Blueberry package {p['id']} {p['version']} - exact accepted identity, ENGINEERING TEST-signed (production signing deferred). "
                f"Licence: {elig[key]['license']}. Installed and verified only by Blueberry itself (Packages), against the identity pins "
                f"compiled into the app; not a production release. manifest sha256 {p['manifest_sha256']}, archive sha256 {p['archive_sha256']}.")
        rel = ensure_public_release(tag, f"Blueberry package {p['id']} {p['version']} (engineering)", body, True, a.dry_run)
        out = {}
        for role, n in names.items():
            out[role] = put_asset(rel, n, blobs[role], "application/zip" if role == "archive" else "application/json", a.dry_run)
        base = f"{DL}/{urllib.parse.quote(tag, safe='/')}"
        kit_entry = {}
        kname = f"{p['id']}-{p['version']}.corresponding-source.tar.gz"
        if elig[key].get("source_kit_required") or (a.kits and os.path.exists(os.path.join(a.kits, kname))):
            kp = os.path.join(a.kits or "", kname)
            if not os.path.exists(kp):
                sys.exit(f"FAIL {key}: its corresponding-source kit {kname} is required beside the binary (same release) and was not built")
            kb = open(kp, "rb").read()
            out["source_kit"] = put_asset(rel, kname, kb, "application/gzip", a.dry_run)
            kit_entry = {"source_kit": f"{base}/{kname}", "source_kit_sha256": sha(kb)}
        published.append({"id": p["id"], "version": p["version"], "manifest_sha256": p["manifest_sha256"], "archive_sha256": p["archive_sha256"],
                          "archive_bytes": p["archive_bytes"], "signature_sha256": p["signature_sha256"], "license": elig[key]["license"],
                          "manifest": f"{base}/{names['manifest']}", "signature": f"{base}/{names['signature']}", "archive": f"{base}/{names['archive']}", **kit_entry})
        ev["packages"].append({"identity": key, "tag": tag, "assets": out})
        print(f"{key}: {tag} {out}")
    # index: merge with the published index (never drops an identity silently), serial + 1 on change
    old = {"serial": 0, "packages": []}
    st, b = anon_get(f"{DL}/{INDEX_TAG}/{INDEX_ASSET}")
    if st == 200:
        old = json.loads(b)
    merged = {f"{e['id']}@{e['version']}": e for e in old.get("packages", [])}
    for e in published:
        merged[f"{e['id']}@{e['version']}"] = e
    pkgs = [merged[k] for k in sorted(merged)]
    changed = pkgs != old.get("packages")
    index = {"schema": "blueberry.package_index.v1", "serial": old.get("serial", 0) + (1 if changed else 0),
             "note": "URL map of public Blueberry package assets. Trust comes only from the identity pins compiled into Blueberry and the package signature; this index establishes nothing.",
             "packages": pkgs}
    data = (json.dumps(index, indent=1, sort_keys=True) + "\n").encode()
    if changed:
        rel = ensure_public_release(INDEX_TAG, "Blueberry public package index v1", "Versioned index of public Blueberry package assets (schema blueberry.package_index.v1). Read anonymously by Blueberry. Not an application release (the updater reads only v<semver> releases).", True, a.dry_run)
        ev["index"] = put_asset(rel, INDEX_ASSET, data, "application/json", a.dry_run, replace=True)
    else:
        ev["index"] = "unchanged"
    ev["index_serial"] = index["serial"]
    ev["index_sha256"] = sha(data)
    # anonymous verification (no Authorization header anywhere below)
    checks = []
    if not a.dry_run:
        st, b = anon_get(f"{DL}/{INDEX_TAG}/{INDEX_ASSET}")
        checks.append({"url": f"{DL}/{INDEX_TAG}/{INDEX_ASSET}", "http": st, "sha256": sha(b) if b else None})
        for e in published:
            for role, field in (("manifest", "manifest_sha256"), ("signature", "signature_sha256"), ("archive", "archive_sha256")):
                st, b = anon_get(e[role])
                ok = st == 200 and b is not None and sha(b) == e[field]
                checks.append({"url": e[role], "http": st, "sha256": sha(b) if b else None, "ok": ok})
                if not ok:
                    ev["anonymous_checks"] = checks
                    json.dump(ev, open(os.path.join(a.evidence, "publish-evidence.json"), "w"), indent=1)
                    sys.exit(f"FAIL anonymous check {e[role]} (HTTP {st})")
    ev["anonymous_checks"] = checks
    json.dump(ev, open(os.path.join(a.evidence, "publish-evidence.json"), "w"), indent=1)
    open(os.path.join(a.evidence, INDEX_ASSET), "wb").write(data)
    print(f"PUBLIC PUBLISH {'DRY-RUN ' if a.dry_run else ''}OK: {len(published)} identities, index serial {index['serial']}")


if __name__ == "__main__":
    main()
