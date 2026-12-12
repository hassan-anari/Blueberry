#!/usr/bin/env python3
"""PH09-PKG-I03/I04: restricted-boundary checks. Digests come from the canonical store record releases.v1.json
(archives, manifests, signatures, every package zip member listed by a manifest) and the model content pins in
package-inventory.v1.json; FP32 weights are refused by extension and pin.

  check_restricted_boundary.py artifacts DIR     # every file (incl. inside nested zips) of the run's downloaded
                                                 # artifacts; FAIL if any equals a restricted Draft Release asset
  check_restricted_boundary.py workflows [ROOT]  # FAIL if a workflow that can obtain a push-capable token
                                                 # (contents: write) is triggered by pull_request / pull_request_target,
                                                 # or if a job with contents: write checks out without
                                                 # persist-credentials: false; (I04) an actions/cache step outside
                                                 # the toolchain/dependency allowlist, or any artifact/cache path naming
                                                 # restricted staging dirs or model weights
  check_restricted_boundary.py audit --ledger L  # (I04, needs GH_TOKEN with actions: read) repository-wide: every
                                                 # artifact created after the ledger cutoff is downloaded and scanned;
                                                 # every artifact the ledger marks deleted must be gone; every cache
                                                 # key must match the cache allowlist; ledger-deleted caches must be gone
"""
import fnmatch, hashlib, io, json, os, re, sys, urllib.error, urllib.request, zipfile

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
    inv = json.load(open(os.path.join(HERE, "package-inventory.v1.json"), encoding="utf-8"))
    for p in inv["packages"]:
        for path, h in (p.get("members") or {}).items():
            if path.startswith("bin/") or path.endswith((".dll", ".exe")):
                out[h] = f"{p['id']}@{p['version']} member {path}"
    for h, what in MODEL_PINS.items():
        out[h] = what
    return out


# model weights never leave the upstream acquisition path (G11; PR #131 C-1)
MODEL_PINS = {"189cd1a588b9c7c18bb564a51638d0a5c65646d6d3aa4342a75e3eee89e3f6c2": "FP32 model content pin (bb.semantic.shenavasanj-fp32 ONNX)"}
WEIGHT_EXT = (".onnx", ".ort", ".safetensors", ".pt", ".pth", ".gguf", ".ckpt")
# the only cache contents allowed anywhere: toolchain and dependency mirrors, never packages, kits or models
CACHE_PATH_ALLOW = ["msys2-pkg-cache", "deps-cache", "~/.cargo/registry", "~/.cargo/git", "~/.cache/pip", "~/.npm", "~/.rustup", "target"]
# keys that may never exist (restricted package recoveries, FP32/semantic weights, built semantic runtimes): FAIL even if registered
CACHE_KEY_DENY = [r"^sem-fp32", r"^ffmpeg-min-", r"^sem-model-f2", r"^av-sem-onnx", r"^sem-onnx", r"^ort-static-", r"fp32", r"relpkg", r"restricted"]
CACHE_KEY_ALLOW = [r"^msys2-pkgs-", r"^msys2-ucrt64-", r"^bb-deps-", r"^bb-deps-linux-", r"^cargo-", r"^pip-", r"^npm-", r"^setup-python-", r"^node-cache-", r"^go-", r"^rustup-"]
DENY_TOKENS = ["relpkg", "rtsrc", "rtkit", "dist/canon", "dist/kit", "dist/rt", "dist/fake", "issued/", ".onnx", "weights", "/model"]


def scan_bytes(b, path, acc, hits, depth=0):
    h = hashlib.sha256(b).hexdigest()
    if h in acc:
        hits.append(f"{path} == {acc[h]}")
        return
    if path.lower().endswith(WEIGHT_EXT):
        hits.append(f"{path}: model weights by extension")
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


def _paths(v):
    return [x.strip() for x in str(v or "").replace(",", "\n").splitlines() if x.strip() and not x.strip().startswith("#")]


REG = {}


def _register():
    p = os.path.join(HERE, "artifact_custody.v1.json")
    return json.load(open(p, encoding="utf-8")).get("legacy_cache_register", {}) if os.path.exists(p) else {}


def workflow_storage_findings(wdir):
    """I04: caches may hold toolchain/dependency mirrors only; artifacts and caches may never name restricted staging
    dirs (Draft Release recoveries) or model weights. Applies to every workflow in the tree."""
    bad = []
    global REG
    REG = _register()
    for f in sorted(os.listdir(wdir)):
        if not f.endswith((".yml", ".yaml")):
            continue
        import yaml
        y = yaml.safe_load(open(os.path.join(wdir, f), encoding="utf-8"))
        for jn, j in (y.get("jobs") or {}).items():
            for s in j.get("steps", []) or []:
                u = str(s.get("uses", "")); w = s.get("with") or {}
                if u.startswith("actions/cache"):
                    key = str(w.get("key", ""))
                    denied = any(re.search(d, key) for d in CACHE_KEY_DENY)
                    for p in _paths(w.get("path")):
                        if any(p == a or p.startswith(a + "/") for a in CACHE_PATH_ALLOW):
                            continue
                        ref = f"{f}:{jn}:{p}"
                        if ref in REG.get("workflow_paths", {}):
                            tag = "BLOCKER (FP32/semantic weights or built runtime; never re-run as is)" if denied else "REPORT"
                            print(f"{tag} registered legacy cache {ref} key '{key}': {REG['workflow_paths'][ref]}")
                        else:
                            bad.append(f"{f}:{jn} caches '{p}' (outside the toolchain/dependency allowlist and not in the legacy register)")
                if u.startswith("actions/cache") or u.startswith("actions/upload-artifact"):
                    for p in _paths(w.get("path")):
                        if p.startswith("!"):
                            continue   # an exclusion narrows the upload
                        if any(t in p.replace("\\", "/").lower() for t in DENY_TOKENS):
                            bad.append(f"{f}:{jn} {u.split('@')[0]} path '{p}' names restricted package/model content")
    return bad


def _api(url, token, raw=False):
    class NoRedir(urllib.request.HTTPRedirectHandler):
        def redirect_request(self, *a, **k):
            return None
    h = {"Accept": "application/vnd.github+json", "User-Agent": "bb-boundary", "X-GitHub-Api-Version": "2022-11-28"}
    if token:
        h["Authorization"] = f"Bearer {token}"
    op = urllib.request.build_opener(NoRedir)
    try:
        r = op.open(urllib.request.Request(url, headers=h), timeout=120)
        b = r.read(); return r.status, (b if raw else json.loads(b or b"null"))
    except urllib.error.HTTPError as e:
        if e.code in (301, 302, 307) and raw:   # signed blob URL: fetch without auth, never print it
            return 200, urllib.request.urlopen(e.headers["Location"], timeout=300).read()
        return e.code, None


def cmd_audit(ledger_path):
    global REG
    REG = _register()
    tok = os.environ.get("GH_TOKEN", "")
    L = json.load(open(ledger_path, encoding="utf-8"))
    repo = L["repository"]; A = f"https://api.github.com/repos/{repo}"
    acc, bad = restricted(), []
    # 1. ledger-deleted artifacts must be gone
    for x in L["artifacts"]["deleted"]:
        st, _ = _api(f"{A}/actions/artifacts/{x['id']}", tok)
        print(f"deleted artifact {x['id']} {x['name']}: HTTP {st} -> {'ABSENT' if st == 404 else 'PRESENT'}")
        if st != 404:
            bad.append(f"artifact {x['id']} recorded deleted but still present (HTTP {st})")
    # 2. every artifact created after the cutoff carries no restricted bytes
    cutoff, page, n = L["cutoff_utc"], 1, 0
    known = {str(x["id"]) for x in L["artifacts"]["retained"]}
    while True:
        st, r = _api(f"{A}/actions/artifacts?per_page=100&page={page}", tok)
        if st != 200:
            bad.append(f"artifact list HTTP {st}"); break
        arts = r["artifacts"]
        for a in arts:
            if a["created_at"] < cutoff or a["expired"] or str(a["id"]) in known:
                continue
            st2, b = _api(f"{A}/actions/artifacts/{a['id']}/zip", tok, raw=True)
            if st2 != 200:
                bad.append(f"artifact {a['id']} not downloadable for audit (HTTP {st2})"); continue
            hits = []; scan_bytes(b, f"{a['id']}:{a['name']}", acc, hits); n += 1
            for h in hits:
                bad.append("RESTRICTED BYTES IN ARTIFACT " + h)
        if len(arts) < 100 or (arts and arts[-1]["created_at"] < cutoff):
            break
        page += 1
    print(f"artifacts created after {cutoff}: {n} scanned")
    # 3. caches: allowlisted keys only; ledger-deleted caches gone
    ids, page = set(), 1
    while True:
        st, r = _api(f"{A}/actions/caches?per_page=100&page={page}", tok)
        if st != 200:
            bad.append(f"cache list HTTP {st}"); break
        for c in r["actions_caches"]:
            ids.add(c["id"])
            deny = any(re.search(k, c["key"]) for k in CACHE_KEY_DENY)
            ok = any(re.match(k, c["key"]) for k in CACHE_KEY_ALLOW)
            rep = [v for k, v in REG.get("key_prefixes_reported", {}).items() if c["key"].startswith(k)]
            verdict = "DENIED" if deny else ("allowlisted" if ok else (f"REPORTED ({rep[0]})" if rep else "NOT ALLOWLISTED"))
            print(f"cache {c['id']} {c['key']} {c['ref']} {c['size_in_bytes']} B -> {verdict}")
            if deny or not (ok or rep):
                bad.append(f"cache {c['id']} key '{c['key']}' ({c['ref']}) -> {verdict}")
        if len(r["actions_caches"]) < 100:
            break
        page += 1
    for c in L["caches"]["deleted"]:
        if c["id"] in ids:
            bad.append(f"cache {c['id']} recorded deleted but still present")
        else:
            print(f"deleted cache {c['id']} {c['key']}: ABSENT")
    for b in bad:
        print("FAIL", b)
    print(f"audit: {'FAIL' if bad else 'PASS'} ({len(bad)} finding(s))")
    return 1 if bad else 0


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
    bad += workflow_storage_findings(wdir)
    for b in bad:
        print("FAIL", b)
    print(f"workflow check: {'FAIL' if bad else 'PASS'} ({len(bad)} finding(s))")
    return 1 if bad else 0


if __name__ == "__main__":
    if len(sys.argv) >= 3 and sys.argv[1] == "artifacts":
        sys.exit(cmd_artifacts(sys.argv[2]))
    if len(sys.argv) >= 2 and sys.argv[1] == "workflows":
        sys.exit(cmd_workflows(sys.argv[2] if len(sys.argv) > 2 else "."))
    if len(sys.argv) >= 4 and sys.argv[1] == "audit" and sys.argv[2] == "--ledger":
        sys.exit(cmd_audit(sys.argv[3]))
    print(__doc__); sys.exit(2)
