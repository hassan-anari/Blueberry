#!/usr/bin/env python3
"""PH06-DUR-I01 (DUR-5): recover an accepted dependency from the pinned preservation bundle.

Fails closed: the outer bundle zip must match bundle.json bundle_sha256, every pinned inner artifact zip must match its
sha256, and the requested inner artifact is extracted exactly as actions/download-artifact would have extracted it.
Nothing is rebuilt or substituted; check_issued.py / take_issued_module run afterwards in the workflow, unchanged.
Uses only the GitHub REST artifact endpoint by artifact id (never a run-id). Requires GH_TOKEN with actions:read.
"""
import argparse, hashlib, io, json, os, sys, urllib.request, zipfile

HERE = os.path.dirname(os.path.abspath(__file__))


class _NoRedirect(urllib.request.HTTPRedirectHandler):
    def redirect_request(self, *a, **k):
        return None


def fetch_bundle(repo, bid, token):
    req = urllib.request.Request(f"https://api.github.com/repos/{repo}/actions/artifacts/{bid}/zip",
                                 headers={"Authorization": f"Bearer {token}", "Accept": "application/vnd.github+json"})
    try:
        urllib.request.build_opener(_NoRedirect).open(req)
        raise SystemExit("expected a redirect to the artifact blob")
    except urllib.error.HTTPError as e:
        if e.code != 302:
            raise SystemExit(f"bundle {bid}: HTTP {e.code} (expired or inaccessible; renew per DUR-2 #97, never rebuild)")
        loc = e.headers["Location"]
    with urllib.request.urlopen(loc) as r:   # pre-signed blob URL: no Authorization header
        return r.read()


def sha(b):
    return hashlib.sha256(b).hexdigest()


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--pin", default=os.path.join(HERE, "bundle.json"))
    ap.add_argument("--repo", default=os.environ.get("GITHUB_REPOSITORY", "hassan-anari/Blueberry"))
    ap.add_argument("--artifact", action="append", default=[], help="ID=DEST: extract inner artifact ID into DEST")
    ap.add_argument("--cache", default="dur_bundle.zip")
    ap.add_argument("--record", help="append a verification record here")
    a = ap.parse_args()
    pin = json.load(open(a.pin, encoding="utf-8"))
    if os.path.exists(a.cache):
        data = open(a.cache, "rb").read()
    else:
        data = fetch_bundle(a.repo, pin["bundle_id"], os.environ["GH_TOKEN"])
        open(a.cache, "wb").write(data)
    out = [f"bundle {pin['bundle_id']} sha256={sha(data)} expected={pin['bundle_sha256']}"]
    if sha(data) != pin["bundle_sha256"]:
        sys.exit("\n".join(out + ["FAIL: outer bundle digest mismatch"]))
    outer = zipfile.ZipFile(io.BytesIO(data))
    names = outer.namelist()
    inner = {}
    for iid, p in pin["inner"].items():
        hit = [n for n in names if n == f"{iid}_{p['name']}.zip"]
        if len(hit) != 1:
            sys.exit(f"FAIL: inner artifact {iid} ({p['name']}) missing from bundle")
        b = outer.read(hit[0])
        out.append(f"inner {iid} {p['name']} sha256={sha(b)} expected={p['sha256']}")
        if sha(b) != p["sha256"]:
            sys.exit("\n".join(out + [f"FAIL: inner artifact {iid} digest mismatch"]))
        inner[iid] = b
    for spec in a.artifact:
        iid, dest = spec.split("=", 1)
        if iid not in inner:
            sys.exit(f"FAIL: artifact {iid} is not pinned in {a.pin}")
        os.makedirs(dest, exist_ok=True)
        z = zipfile.ZipFile(io.BytesIO(inner[iid]))
        for n in z.namelist():
            if n.startswith("/") or ".." in n.replace("\\", "/").split("/"):
                sys.exit(f"FAIL: unsafe path {n}")
        z.extractall(dest)
        out.append(f"extracted {iid} -> {dest} ({len(z.namelist())} entries)")
    out.append("RECOVERY OK (no run-id download)")
    text = "\n".join(out)
    print(text)
    if a.record:
        os.makedirs(os.path.dirname(a.record) or ".", exist_ok=True)
        open(a.record, "a", encoding="utf-8").write(text + "\n")


if __name__ == "__main__":
    main()
