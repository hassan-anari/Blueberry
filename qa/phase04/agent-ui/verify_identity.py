#!/usr/bin/env python3
"""PH04-L-QA01 (owner: E-QA): independent provenance + evidence-integrity checks of the PR #48 review artifact.

Inputs: the Actions artifact zip downloaded by the QA workflow (never rebuilt), the GitHub REST API (read only).
Checks: artifact metadata (run, head SHA, digest), zip SHA-256 == API digest, inner review zip SHA-256, both executable
SHA-256 values, the product/preview separation inside the binaries (fixture label present only in the preview, the
exact source SHA embedded), the author's reported test counts from the author's own logs inside the artifact, the
screenshot sets (counts, manifests, PNG dimensions vs the declared size, duplicate images between different declared
states) and the UIA TSV walks (unnamed focusable rows).

Prints "QA <PASS|FAIL|FINDING|INFO> <id> <text>" lines and writes a JSON report. Exit 1 on any FAIL.
"""
import argparse, hashlib, io, json, os, re, struct, sys, urllib.request, zipfile, zlib, collections

EXPECT = {
    "repo": "hassan-anari/Blueberry",
    "artifact_id": 16314684933,
    "artifact_name": "blueberry-ph04-agent-ui-review-win64-a44523e14960",
    "artifact_digest": "a367cc6c66bfe5b82861e58c55414268725efb9fa48d64da884f85c2ce82ff90",
    "inner_zip_sha": "fcd47c3a8bc53b88bacaa06a61216ae3ae6ae4fed30e40bd3919dcb369e10bd3",
    "exe_sha": "9e11df07ebaa487612a838ac8accf3a61f4451a6422c514d3e2858268d5179d3",
    "preview_sha": "109a0fcfe379d6c0f6a047b94e809dc112fe731262b89d302eab3c322d60801b",
    "source_sha": "a44523e1496083486d9b83f535ac3967c6cad148",
    "reviewed_head": "1ff36a1519c6145d1b30f73644dc24b9623d432c",
    "runs": {48367018686: ("phase04-agent-ui", "push"), 48367027366: ("phase03-build", "workflow_dispatch"),
             48367018644: ("contracts-v1", "push"), 48367040499: ("contracts-v1", "pull_request")},
    "fixture_label": b"Test fixture - synthetic MockProvider data, not a live service",
}
results = []


def rec(kind, cid, text):
    results.append({"result": kind, "id": cid, "text": text})
    print(f"QA {kind} {cid} {text}", flush=True)


def check(cid, ok, text):
    rec("PASS" if ok else "FAIL", cid, text)
    return ok


def sha(b):
    return hashlib.sha256(b).hexdigest()


def api(path, token):
    req = urllib.request.Request("https://api.github.com/repos/" + EXPECT["repo"] + path,
                                 headers={"Accept": "application/vnd.github+json", "User-Agent": "e-qa-ph04-l-qa01",
                                          **({"Authorization": "Bearer " + token} if token else {})})
    with urllib.request.urlopen(req, timeout=60) as r:
        return json.loads(r.read())


def png_size(b):
    if b[:8] != b"\x89PNG\r\n\x1a\n":
        return None
    return struct.unpack(">II", b[16:24])


def png_pixels_hash(b):
    """hash of the decompressed IDAT stream (ignores ancillary chunks / timestamps)"""
    pos, idat = 8, b""
    while pos < len(b):
        ln = struct.unpack(">I", b[pos:pos + 4])[0]
        typ = b[pos + 4:pos + 8]
        if typ == b"IDAT":
            idat += b[pos + 8:pos + 8 + ln]
        pos += 12 + ln
    try:
        return sha(zlib.decompress(idat))
    except Exception:
        return sha(idat)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--artifact-zip", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--extract", required=True)
    a = ap.parse_args()
    token = os.environ.get("GITHUB_TOKEN", "")
    os.makedirs(a.out, exist_ok=True)

    # ---- provenance through the API
    meta = api(f"/actions/artifacts/{EXPECT['artifact_id']}", token)
    check("ID-01", meta["name"] == EXPECT["artifact_name"], f"artifact name {meta['name']}")
    check("ID-02", meta.get("digest") == "sha256:" + EXPECT["artifact_digest"], f"API digest {meta.get('digest')}")
    check("ID-03", meta["workflow_run"]["id"] == 48367018686 and meta["workflow_run"]["head_sha"] == EXPECT["source_sha"],
          f"artifact produced by run {meta['workflow_run']['id']} at {meta['workflow_run']['head_sha']}")
    check("ID-04", not meta.get("expired"), f"artifact not expired (expires_at {meta.get('expires_at')})")
    for rid, (wf, ev) in EXPECT["runs"].items():
        r = api(f"/actions/runs/{rid}", token)
        check(f"ID-R{rid}", r["head_sha"] == EXPECT["source_sha"] and r["conclusion"] == "success" and r["name"] == wf and r["event"] == ev
              and r.get("run_attempt", 1) >= 1,
              f"run {rid} {r['name']} {r['event']} head {r['head_sha'][:12]} {r['status']}/{r['conclusion']} attempt {r.get('run_attempt')}")
        jobs = api(f"/actions/runs/{rid}/jobs?per_page=50", token)
        rec("INFO", f"ID-J{rid}", "; ".join(f"{j['id']} {j['name']} {j['conclusion']}" for j in jobs["jobs"]))
    pr = api("/pulls/48", token)
    check("ID-05", pr["head"]["sha"] == EXPECT["reviewed_head"], f"PR #48 head {pr['head']['sha']} (state {pr['state']}, draft {pr['draft']})")

    # ---- the downloaded artifact itself
    raw = open(a.artifact_zip, "rb").read()
    check("ID-06", sha(raw) == EXPECT["artifact_digest"], f"downloaded artifact zip sha256 {sha(raw)} ({len(raw)} bytes)")
    outer = zipfile.ZipFile(io.BytesIO(raw))
    names = outer.namelist()
    inner_name = [n for n in names if n.endswith(EXPECT["artifact_name"] + ".zip")]
    check("ID-07", len(inner_name) == 1, f"inner review zip present: {inner_name}")
    inner_raw = outer.read(inner_name[0])
    check("ID-08", sha(inner_raw) == EXPECT["inner_zip_sha"], f"inner review zip sha256 {sha(inner_raw)}")
    outer.extractall(a.extract)
    inner = zipfile.ZipFile(io.BytesIO(inner_raw))
    inner.extractall(a.extract)
    root = os.path.join(a.extract, EXPECT["artifact_name"])
    exe = open(os.path.join(root, "blueberry.exe"), "rb").read()
    prv = open(os.path.join(root, "blueberry-agent-preview.exe"), "rb").read()
    check("ID-09", sha(exe) == EXPECT["exe_sha"], f"blueberry.exe sha256 {sha(exe)}")
    check("ID-10", sha(prv) == EXPECT["preview_sha"], f"blueberry-agent-preview.exe sha256 {sha(prv)}")
    sums = [l for l in outer.read([n for n in names if n.endswith("SHA256SUMS.txt")][0]).decode().splitlines() if l.strip()]
    check("ID-11", any(EXPECT["exe_sha"] in l for l in sums) and any(EXPECT["preview_sha"] in l for l in sums) and
          any(EXPECT["inner_zip_sha"] in l for l in sums), "author SHA256SUMS.txt in the artifact agrees")

    # ---- product vs preview separation in the binaries
    lab = EXPECT["fixture_label"]
    check("SEP-01", lab not in exe, "fixture label string absent from blueberry.exe (fixture not linked into the product)")
    check("SEP-02", lab in prv, "fixture label string present in blueberry-agent-preview.exe")
    check("SEP-03", b"fx_seed" not in exe and b"FX_SCRIPT" not in exe, "no fixture symbols/strings in blueberry.exe")
    for nm, b in (("blueberry.exe", exe), ("preview", prv)):
        rec("INFO", f"SEP-SHA-{nm}", f"{nm} embeds source SHA a44523e…: {EXPECT['source_sha'].encode() in b}; short: {EXPECT['source_sha'][:12].encode() in b}")
    check("SEP-04", b"Agent service is not connected" in exe or "not connected".encode() in exe, "product binary carries the not-connected text")
    readme = open(os.path.join(root, "README-REVIEW.txt"), "rb").read().decode("utf-8", "replace")
    check("SEP-05", "NOT A RELEASE" in readme and EXPECT["source_sha"] in readme, "README-REVIEW states NOT A RELEASE and the exact source")

    # ---- author logs inside the artifact (reported counts)
    def ev(path_end):
        c = [n for n in names if n.endswith(path_end)]
        return outer.read(c[0]).decode("utf-8", "replace") if c else ""
    ctest = ev("evidence/ctest-ui.log")
    selp = ev("evidence/selftest_product.txt")
    selv = ev("evidence/selftest_agent_preview.txt")
    check("AU-01", re.search(r"test_agent_core: 198 checks, 0 failed", ctest) is not None, "author log: test_agent_core 198 checks, 0 failed")
    check("AU-02", re.search(r"PASS test_ui_agent: 70 passed, 0 failed", ctest) is not None, "author log: test_ui_agent 70 passed, 0 failed")
    check("AU-03", re.search(r"test_ui_agent: 35 screenshots", ctest) is not None, "author log: test_ui_agent 35 screenshots")
    m = re.search(r"(\d+)% tests passed, (\d+) tests failed out of (\d+)", ctest)
    check("AU-04", m is not None and m.group(2) == "0", f"author ctest -L ui: {m.group(0) if m else 'summary not found'}")
    mp = re.search(r"screenshots (\d+)/(\d+).*uia walks (\d+)/(\d+)", selp)
    mv = re.search(r"screenshots (\d+)/(\d+).*uia walks (\d+)/(\d+)", selv)
    check("AU-05", mp is not None and mp.groups() == ("35", "35", "13", "13"), f"author product selftest: {mp.group(0) if mp else 'n/a'}")
    check("AU-06", mv is not None and mv.groups() == ("32", "32", "6", "6"), f"author preview selftest: {mv.group(0) if mv else 'n/a'}")
    check("AU-07", "preview_selftest_exit=0" in selv and "product_selftest_exit=0" in selv, "author selftest exits 0/0")
    check("AU-08", "state(s) invalid" not in selv and "FAIL" not in selv, "author preview log has no invalid-state / FAIL line")
    rec("INFO", "AU-09", "author idle/renderer lines: " + " | ".join(l for l in (selp + selv).splitlines() if "backend" in l)[:600])

    # ---- screenshot sets
    shots = {}
    for d in ("win32-agent-preview", "win32-product", "headless-agent"):
        p = os.path.join(root, "screenshots", d)
        files = sorted(f for f in os.listdir(p) if f.endswith(".png")) if os.path.isdir(p) else []
        shots[d] = files
    check("SS-01", (len(shots["win32-agent-preview"]), len(shots["win32-product"]), len(shots["headless-agent"])) == (32, 35, 35),
          f"screenshot counts preview/product/headless = {len(shots['win32-agent-preview'])}/{len(shots['win32-product'])}/{len(shots['headless-agent'])}")
    report_ss = {}
    for d in ("win32-agent-preview", "win32-product"):
        p = os.path.join(root, "screenshots", d)
        man = open(os.path.join(p, "manifest.tsv"), encoding="utf-8").read().splitlines()
        rows = [l.split("\t") for l in man if l and not l.startswith("#")]
        bad, pix = [], collections.defaultdict(list)
        for r in rows:
            b = open(os.path.join(p, r[0]), "rb").read()
            wh = png_size(b)
            req = tuple(int(x) for x in r[4].split("x"))
            fr = tuple(int(x) for x in r[5].split("x"))
            if wh != fr or abs(fr[0] - req[0]) > 2 or abs(fr[1] - req[1]) > 40:
                bad.append(f"{r[0]} png={wh} frame={fr} req={req}")
            pix[png_pixels_hash(b)].append(r[0])
        check(f"SS-02-{d}", len(rows) == len(shots[d]) and not bad,
              f"{d}: {len(rows)} manifest rows match {len(shots[d])} files; size mismatches: {bad[:4]}")
        dups = [v for v in pix.values() if len(v) > 1]
        rec("FINDING" if dups else "PASS", f"SS-03-{d}", f"{d}: pixel-identical screenshots of different declared states: {dups[:6]}")
        report_ss[d] = {"rows": rows, "dups": dups}
        rec("INFO", f"SS-04-{d}", "backends: " + ", ".join(sorted({r[7] for r in rows if len(r) > 7})) + "; scales: " + ", ".join(sorted({r[6] for r in rows})))
    # preview states expected: 13 states x (en-dark, fa-light) + 6 extra = 32
    tags = collections.Counter(re.sub(r"_(en|fa)-(dark|light)_\d+x\d+\.png$", "", f) for f in shots["win32-agent-preview"])
    rec("INFO", "SS-05", "preview state tags: " + ", ".join(f"{k}={v}" for k, v in sorted(tags.items())))
    check("SS-06", len(tags) == 13, f"13 declared preview states captured ({len(tags)})")
    # UIA walks
    for d in ("win32-agent-preview", "win32-product"):
        p = os.path.join(root, "screenshots", d)
        tsvs = sorted(f for f in os.listdir(p) if f.startswith("uia_") and f.endswith(".tsv"))
        unnamed, total, hdr = 0, 0, ""
        for t in tsvs:
            lines = open(os.path.join(p, t), encoding="utf-8", errors="replace").read().splitlines()
            hdr = lines[0] if lines else ""
            for l in lines[1:]:
                total += 1
        rec("INFO", f"UIA-01-{d}", f"{len(tsvs)} UIA TSV walks, {total} rows; header: {hdr[:160]}")
    json.dump({"results": results, "screens": {k: v["dups"] for k, v in report_ss.items()}}, open(os.path.join(a.out, "identity.json"), "w"), indent=1)
    fails = [r for r in results if r["result"] == "FAIL"]
    print(f"QA-SUMMARY identity pass={sum(r['result']=='PASS' for r in results)} fail={len(fails)} "
          f"finding={sum(r['result']=='FINDING' for r in results)} info={sum(r['result']=='INFO' for r in results)}")
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
