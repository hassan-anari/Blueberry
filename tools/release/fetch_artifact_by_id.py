#!/usr/bin/env python3
"""PH09-PKG-I02 (T-1): recover an Actions artifact BY ARTIFACT ID and verify it by digest (never by run-id, never a
rebuild). Fails closed on HTTP errors (expired/inaccessible), an outer zip digest mismatch, a missing or mismatching
required member, or an unsafe path. Extracts exactly as actions/download-artifact would.

  GH_TOKEN=... python3 fetch_artifact_by_id.py --id 16514311812 --sha256 <64 hex> --dest rtkit \
      [--require NAME=SHA256 ...] [--only NAME ...] [--cache file.zip] [--record log.txt]

--only limits extraction to the named members (default: everything).
"""
import argparse, hashlib, io, os, sys, urllib.error, urllib.request, zipfile


class _NoRedirect(urllib.request.HTTPRedirectHandler):
    def redirect_request(self, *a, **k):
        return None


def fetch(repo, aid, token):
    req = urllib.request.Request(f"https://api.github.com/repos/{repo}/actions/artifacts/{aid}/zip",
                                 headers={"Authorization": f"Bearer {token}", "Accept": "application/vnd.github+json"})
    try:
        urllib.request.build_opener(_NoRedirect).open(req)
        raise SystemExit("expected a redirect to the artifact blob")
    except urllib.error.HTTPError as e:
        if e.code != 302:
            raise SystemExit(f"artifact {aid}: HTTP {e.code} (expired or inaccessible; recover from its preservation copy, never rebuild)")
        loc = e.headers["Location"]
    with urllib.request.urlopen(loc) as r:
        return r.read()


def sha(b):
    return hashlib.sha256(b).hexdigest()


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--id", required=True)
    ap.add_argument("--sha256", required=True)
    ap.add_argument("--dest", required=True)
    ap.add_argument("--require", action="append", default=[])
    ap.add_argument("--only", action="append", default=[])
    ap.add_argument("--repo", default=os.environ.get("GITHUB_REPOSITORY", "hassan-anari/Blueberry"))
    ap.add_argument("--cache")
    ap.add_argument("--record")
    a = ap.parse_args()
    if a.cache and os.path.exists(a.cache):
        data = open(a.cache, "rb").read()
    else:
        data = fetch(a.repo, a.id, os.environ["GH_TOKEN"])
        if a.cache:
            open(a.cache, "wb").write(data)
    out = [f"artifact {a.id} sha256={sha(data)} expected={a.sha256}"]
    if sha(data) != a.sha256:
        sys.exit("\n".join(out + ["FAIL: artifact digest mismatch"]))
    z = zipfile.ZipFile(io.BytesIO(data))
    names = z.namelist()
    for n in names:
        if n.startswith("/") or ".." in n.replace("\\", "/").split("/"):
            sys.exit(f"FAIL: unsafe path {n}")
    for spec in a.require:
        n, want = spec.split("=", 1)
        if n not in names:
            sys.exit("\n".join(out + [f"FAIL: required member {n} missing"]))
        got = sha(z.read(n))
        out.append(f"member {n} sha256={got} expected={want}")
        if got != want:
            sys.exit("\n".join(out + [f"FAIL: member {n} digest mismatch"]))
    os.makedirs(a.dest, exist_ok=True)
    sel = a.only or names
    for n in sel:
        if n not in names:
            sys.exit(f"FAIL: member {n} not in artifact")
        z.extract(n, a.dest)
    out.append(f"extracted {len(sel)} of {len(names)} entries -> {a.dest}")
    out.append(f"RECOVERY OK by artifact id {a.id} (no run-id download, no rebuild)")
    text = "\n".join(out)
    print(text)
    if a.record:
        os.makedirs(os.path.dirname(a.record) or ".", exist_ok=True)
        open(a.record, "a", encoding="utf-8").write(text + "\n")


if __name__ == "__main__":
    main()
