#!/usr/bin/env python3
"""PH09-PKG-I01: read-only recovery-by-digest check for packaging/distribution/package-inventory.v1.json.

For every package location that names an Actions artifact, the tool obtains the artifact zip (from --cache-dir, or by
artifact id through the GitHub REST API with --download), verifies the outer artifact digest, descends the recorded
path (nested zips allowed), and verifies the archive, manifest and signature digests of the package. It never
uploads, renames, deletes, re-signs or rebuilds anything.

Exit codes: 0 = every examined location verified and every package marked VERIFIED-RECOVERABLE has >= 1 verified
location; 1 = digest mismatch, missing member or a recoverable package without a verified location; 2 = usage error.
Packages whose status starts with UNAVAILABLE or IDENTITY-ONLY are reported, never counted as failures.

Examples:
  python tools/release/verify_package_inventory.py --cache-dir art            # offline, zips named <artifact_id>.zip
  GH_TOKEN=... python tools/release/verify_package_inventory.py --download --cache-dir art --warn-days 30
  python tools/release/verify_package_inventory.py --self-test
"""
import argparse, datetime, hashlib, io, json, os, sys, tempfile, urllib.request, zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
DEFAULT_INV = os.path.normpath(os.path.join(HERE, "..", "..", "packaging", "distribution", "package-inventory.v1.json"))


def sha(b):
    return hashlib.sha256(b).hexdigest()


def fetch_artifact(repo, aid, dest):
    url = f"https://api.github.com/repos/{repo}/actions/artifacts/{aid}/zip"
    hdr = {"Accept": "application/vnd.github+json"}
    tok = os.environ.get("GH_TOKEN") or os.environ.get("GITHUB_TOKEN")
    if tok:
        hdr["Authorization"] = f"Bearer {tok}"
    req = urllib.request.Request(url, headers=hdr)
    with urllib.request.urlopen(req) as r:  # redirects to short-lived blob storage
        data = r.read()
    with open(dest, "wb") as fh:
        fh.write(data)
    return data


def descend(data, path):
    """Return (bytes of the last member, the zip that contains it, the member's directory)."""
    cur = data
    for i, member in enumerate(path):
        z = zipfile.ZipFile(io.BytesIO(cur))
        names = set(z.namelist())
        if member not in names:
            raise KeyError(f"member '{member}' missing (level {i})")
        if ".." in member.split("/") or member.startswith("/"):
            raise KeyError(f"unsafe member '{member}'")
        if i == len(path) - 1:
            return z.read(member), z, member.rsplit("/", 1)[0] + "/" if "/" in member else ""
        cur = z.read(member)
    raise KeyError("empty path")


def parse_expiry(s):
    try:
        return datetime.datetime.strptime(s, "%Y-%m-%d %H:%M %z")
    except (TypeError, ValueError):
        return None


def verify(inv, cache_dir, download, repo, warn_days, now):
    lines, failures, blobs = [], 0, {}
    for p in inv["packages"]:
        ident = f"{p['id']} {p['version']}"
        status = p.get("status", "")
        declared_unavailable = status.startswith(("UNAVAILABLE", "IDENTITY-ONLY"))
        verified_locs = 0
        for loc in p.get("locations", []):
            aid = loc.get("artifact_id")
            if not aid or "path" not in loc:
                lines.append(f"  INFO  {ident}: {loc.get('role', '')} {json.dumps({k: v for k, v in loc.items() if k != 'role'})}")
                continue
            exp = parse_expiry(loc.get("expires"))
            if exp and now >= exp:
                lines.append(f"  EXPIRED {ident}: artifact {aid} expired {loc['expires']}")
                continue
            if aid not in blobs:
                fn = os.path.join(cache_dir, f"{aid}.zip") if cache_dir else None
                if fn and os.path.exists(fn):
                    blobs[aid] = open(fn, "rb").read()
                elif download:
                    if not fn:
                        fn = os.path.join(tempfile.mkdtemp(), f"{aid}.zip")
                    try:
                        blobs[aid] = fetch_artifact(repo, aid, fn)
                    except Exception as e:  # network / auth / expiry
                        blobs[aid] = e
                else:
                    blobs[aid] = None
            data = blobs[aid]
            if data is None:
                lines.append(f"  SKIP  {ident}: artifact {aid} not in cache (use --download)")
                continue
            if isinstance(data, Exception):
                lines.append(f"  FAIL  {ident}: artifact {aid} download failed: {data}")
                failures += 1
                continue
            got = sha(data)
            if got != loc["artifact_sha256"]:
                lines.append(f"  FAIL  {ident}: artifact {aid} sha256 {got} != {loc['artifact_sha256']}")
                failures += 1
                continue
            try:
                body, z, d = descend(data, loc["path"])
                bad = []
                for i, f in enumerate(p["files"]):
                    b = body if i == 0 else z.read(d + f["name"])
                    if sha(b) != f["sha256"] or (f.get("bytes") and len(b) != f["bytes"]):
                        bad.append(f"{f['name']} sha256 {sha(b)} size {len(b)}")
                entry = p.get("entry")
                if entry and entry.get("sha256"):
                    eb = zipfile.ZipFile(io.BytesIO(body)).read(entry["name"])
                    if sha(eb) != entry["sha256"]:
                        bad.append(f"entry {entry['name']} sha256 {sha(eb)}")
            except (KeyError, zipfile.BadZipFile) as e:
                bad = [str(e)]
            if bad:
                lines.append(f"  FAIL  {ident}: artifact {aid} {'/'.join(loc['path'])}: " + "; ".join(bad))
                failures += 1
                continue
            verified_locs += 1
            left = (exp - now).days if exp else None
            warn = f" WARN expires in {left} d" if (left is not None and left < warn_days) else ""
            lines.append(f"  OK    {ident}: artifact {aid} ({loc['role']}) expires {loc.get('expires')}{warn}")
        if declared_unavailable:
            verdict = "UNAVAILABLE/IDENTITY-ONLY (declared)"
        elif verified_locs:
            verdict = f"RECOVERABLE ({verified_locs} verified location(s))"
        else:
            verdict = "NOT VERIFIED"
            if status.startswith("VERIFIED-RECOVERABLE"):
                failures += 1
                verdict = "FAIL: no verified location"
        lines.append(f"= {ident}: {verdict}")
    return failures, lines


def self_test():
    inner = io.BytesIO()
    with zipfile.ZipFile(inner, "w") as z:
        z.writestr("pkg/a-1.0.0.zip", b"ARCHIVE")
        z.writestr("pkg/a-1.0.0.manifest.json", b"{}")
    outer = io.BytesIO()
    with zipfile.ZipFile(outer, "w") as z:
        z.writestr("inner.zip", inner.getvalue())
    good = outer.getvalue()

    def inv(digest):
        return {"packages": [{"id": "a", "version": "1.0.0", "status": "VERIFIED-RECOVERABLE",
                              "files": [{"name": "a-1.0.0.zip", "sha256": sha(b"ARCHIVE")},
                                        {"name": "a-1.0.0.manifest.json", "sha256": sha(b"{}")}],
                              "locations": [{"artifact_id": 1, "artifact_sha256": digest, "expires": "2999-01-01 00:00 +0000",
                                             "path": ["inner.zip", "pkg/a-1.0.0.zip"], "role": "t"}]}]}
    now = datetime.datetime.now(datetime.timezone.utc)
    with tempfile.TemporaryDirectory() as d:
        open(os.path.join(d, "1.zip"), "wb").write(good)
        f1, _ = verify(inv(sha(good)), d, False, "", 30, now)
        flipped = bytearray(good)
        flipped[len(flipped) // 2] ^= 1
        open(os.path.join(d, "1.zip"), "wb").write(bytes(flipped))
        f2, _ = verify(inv(sha(good)), d, False, "", 30, now)
        f3, _ = verify(inv(sha(bytes(flipped))), d, False, "", 30, now)
    ok = f1 == 0 and f2 >= 1 and f3 >= 1
    print(f"self-test: accept={f1 == 0} refuse-flipped-outer={f2 >= 1} refuse-inner-mismatch={f3 >= 1} -> {'PASS' if ok else 'FAIL'}")
    return 0 if ok else 1


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--inventory", default=DEFAULT_INV)
    ap.add_argument("--cache-dir", help="directory with <artifact_id>.zip files (written to when --download)")
    ap.add_argument("--download", action="store_true", help="download missing artifacts by id (GH_TOKEN/GITHUB_TOKEN)")
    ap.add_argument("--repo", default=os.environ.get("GITHUB_REPOSITORY", "hassan-anari/Blueberry"))
    ap.add_argument("--warn-days", type=int, default=30)
    ap.add_argument("--only", action="append", default=[], help="check only this package id (repeatable)")
    ap.add_argument("--record", help="write the report here")
    ap.add_argument("--self-test", action="store_true")
    a = ap.parse_args()
    if a.self_test:
        return self_test()
    if a.cache_dir:
        os.makedirs(a.cache_dir, exist_ok=True)
    inv = json.load(open(a.inventory, encoding="utf-8"))
    if a.only:
        inv = dict(inv, packages=[p for p in inv["packages"] if p["id"] in a.only])
    now = datetime.datetime.now(datetime.timezone.utc)
    failures, lines = verify(inv, a.cache_dir, a.download, a.repo, a.warn_days, now)
    head = [f"inventory {os.path.basename(a.inventory)} sha256={sha(open(a.inventory, 'rb').read())}",
            f"checked {now.isoformat(timespec='seconds')} packages={len(inv['packages'])} failures={failures}"]
    text = "\n".join(head + lines + [("RESULT: OK" if failures == 0 else "RESULT: FAIL")]) + "\n"
    sys.stdout.write(text)
    if a.record:
        open(a.record, "w", encoding="utf-8", newline="\n").write(text)
    return 0 if failures == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
