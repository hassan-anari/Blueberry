#!/usr/bin/env python3
"""PH09-PKG-I03: restricted-boundary checks. Uses only public data (digests committed in releases.v1.json and
workflow files); needs no token.

  check_restricted_boundary.py artifacts DIR     # every file (incl. inside nested zips) of the run's downloaded
                                                 # artifacts; FAIL if any equals a restricted Draft Release asset
  check_restricted_boundary.py workflows [ROOT]  # FAIL if a workflow that can obtain a push-capable token
                                                 # (contents: write) is triggered by pull_request / pull_request_target,
                                                 # or if a job with contents: write checks out without
                                                 # persist-credentials: false
"""
import hashlib, io, json, os, sys, zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
SKIP = {"PROVENANCE.json", "SHA256SUMS.txt"}   # generated per draft; not package bytes


def restricted():
    st = json.load(open(os.path.join(HERE, "releases.v1.json"), encoding="utf-8"))["releases"]
    out = {}
    for k, v in st.items():
        if k.startswith("probe/") or k.startswith("evidence/"):
            continue   # the probe is harmless text; the FP32 evidence is text-only measurement records
        for n, a in v["assets"].items():
            if n in SKIP or n.endswith(("packages.json", "SHA256SUMS.txt")):
                continue   # index metadata (digests only) is not package content
            out[a["sha256"]] = f"{k}:{n}"
    return out


def scan_bytes(b, path, acc, hits, depth=0):
    h = hashlib.sha256(b).hexdigest()
    if h in acc:
        hits.append(f"{path} == {acc[h]}")
        return
    if depth < 4 and b[:4] == b"PK\x03\x04":
        try:
            z = zipfile.ZipFile(io.BytesIO(b))
        except zipfile.BadZipFile:
            return
        for n in z.namelist():
            if not n.endswith("/"):
                scan_bytes(z.read(n), f"{path}!{n}", acc, hits, depth + 1)


def cmd_artifacts(d):
    acc, hits, n = restricted(), [], 0
    for root, _, files in os.walk(d):
        for f in files:
            p = os.path.join(root, f)
            scan_bytes(open(p, "rb").read(), os.path.relpath(p, d), acc, hits)
            n += 1
    for h in hits:
        print("RESTRICTED BYTES IN ARTIFACT:", h)
    print(f"artifact scan: {n} files, {len(acc)} restricted digests, {len(hits)} hit(s) -> {'FAIL' if hits else 'PASS'}")
    return 1 if hits else 0


def cmd_workflows(root):
    import yaml
    bad = []
    wdir = os.path.join(root, ".github", "workflows")
    for f in sorted(os.listdir(wdir)):
        if not f.endswith((".yml", ".yaml")):
            continue
        y = yaml.safe_load(open(os.path.join(wdir, f), encoding="utf-8"))
        on = y.get(True, y.get("on")) or {}
        trig = set(on if isinstance(on, (list, dict)) else [on])
        top = (y.get("permissions") or {}) if isinstance(y.get("permissions"), dict) else {}
        for jn, j in (y.get("jobs") or {}).items():
            perm = j.get("permissions", top)
            if not (isinstance(perm, dict) and perm.get("contents") == "write") and perm != "write-all":
                continue
            if trig & {"pull_request", "pull_request_target"}:
                bad.append(f"{f}:{jn} has contents: write and is triggered by {sorted(trig & {'pull_request', 'pull_request_target'})}")
            for s in j.get("steps", []):
                if str(s.get("uses", "")).startswith("actions/checkout@") and (s.get("with") or {}).get("persist-credentials") is not False:
                    bad.append(f"{f}:{jn} checks out with persisted credentials")
            print(f"privileged job {f}:{jn} triggers={sorted(map(str, trig))}")
    for b in bad:
        print("FAIL", b)
    print(f"workflow check: {'FAIL' if bad else 'PASS'} ({len(bad)} finding(s))")
    return 1 if bad else 0


if __name__ == "__main__":
    if len(sys.argv) >= 3 and sys.argv[1] == "artifacts":
        sys.exit(cmd_artifacts(sys.argv[2]))
    if len(sys.argv) >= 2 and sys.argv[1] == "workflows":
        sys.exit(cmd_workflows(sys.argv[2] if len(sys.argv) > 2 else "."))
    print(__doc__); sys.exit(2)
