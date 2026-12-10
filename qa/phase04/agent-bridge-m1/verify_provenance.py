#!/usr/bin/env python3
"""PH04-AB-M1-QA01 (owner: E-QA) — provenance and evidence-class verification for PR #67.

Reads the GitHub REST API (GITHUB_TOKEN with actions:read) and the reviewed git history; never writes to GitHub.
For each of the seven author runs: workflow, event, head_sha, attempt, conclusion, and the commit the job ACTUALLY
checked out (from its own log): commit-exact (== 4c78929) vs PR merge tree (refs/pull/67/merge, a merge commit of
4c78929 into the base). Artifacts: id, name, run, digest; the reviewed artifact 16349618110 is downloaded and its
inner zip + executables are hashed and the embedded source SHA is checked.
usage: verify_provenance.py --out <dir> [--repo <git dir with full history>]"""
import argparse, hashlib, io, json, os, re, subprocess, sys, urllib.request, zipfile

OWNER_REPO = "hassan-anari/Blueberry"
EXEC_SHA = "4c78929fd10433dd25cfae8f3fc672ef6302a4bb"
DOC_HEAD = "1affa09466d23af56c16e9f78b85c805f3c37fe0"
RUNS = {
    48433863373: "phase04-win-agent-e2e (Windows TLS E2E)",
    48433854870: "phase03-e2e (Linux E2E)",
    48435698262: "phase04-agent-ui (Agent UI)",
    48435703839: "phase03-build (Windows build)",
    48433863537: "server-ci",
    48433863396: "contracts-v1 (PR)",
    48433855401: "contracts-v1 (push)",
}
ARTIFACTS = {  # id: (run, name, zip sha256 as M1_EVIDENCE.md records it)
    16350960218: (48435703839, "blueberry-ph03-win64-4c78929fd104", "b3b72c927afaccbac9bb85614a86b475480aff9eee255f5937f5e0e262130dc2"),
    16350865265: (48435703839, "blueberry-ph03-evidence-debug-asserts-1", "478d2819f51738dc80ceb8685b550155053047f84af45dc37b0dd7c1c9ec38bc"),
    16350330704: (48435703839, "blueberry-ph03-evidence-stubs-1", "2ed00b1b40e93edea3befa5b4ef4f6908b657af145a9e91d1adcd8362684b523"),
    16349618110: (48435698262, "blueberry-ph04-agent-ui-review-win64-4c78929fd104", "c812e3a5819b75354725e8d357b50f7427b9b1f51b4c1d8e12007cb237e24b33"),
    16349541544: (48433863373, "phase04-win-agent-e2e-evidence", "f87a33094e791ed855c2a90e2ae87c2481c4302a1686c5e02dfb05a5c34f31b0"),
    16349087601: (48433854870, "phase03-e2e-evidence", "a95cf689d0feeca84ae085aad5714456cefdf10d12f9cd57000da4e23f1f35e2"),
}
REVIEWED = 16349618110
RES = []


def q(kind, cid, text):
    RES.append((kind, cid, text))
    print(f"QA {kind} {cid} {text}", flush=True)


def api(path, raw=False):
    req = urllib.request.Request("https://api.github.com/repos/" + OWNER_REPO + path,
                                 headers={"Accept": "application/vnd.github+json", "X-GitHub-Api-Version": "2022-11-28"})
    # unredirected: logs and artifact zips redirect to signed blob URLs that refuse a second credential
    req.add_unredirected_header("Authorization", "Bearer " + os.environ["GITHUB_TOKEN"])
    with urllib.request.urlopen(req, timeout=120) as r:
        data = r.read()
    return data if raw else json.loads(data)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", required=True)
    ap.add_argument("--repo", default=".")
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    git = lambda *x: subprocess.run(["git", "-C", a.repo, *x], capture_output=True, text=True).stdout.strip()  # noqa: E731

    pr = api("/pulls/67")
    q("PASS" if pr["head"]["sha"] == DOC_HEAD else "FAIL", "PV-01", f"PR #67 head {pr['head']['sha']} (expected {DOC_HEAD}); base {pr['base']['ref']} draft={pr['draft']}")
    changed = git("diff", "--name-only", EXEC_SHA, DOC_HEAD).split()
    q("PASS" if changed and all(p.startswith("docs/") for p in changed) else "FAIL", "PV-02",
      f"{EXEC_SHA[:10]}..{DOC_HEAD[:10]} touches docs only: {changed}")

    table = []
    for rid, label in RUNS.items():
        r = api(f"/actions/runs/{rid}")
        jobs = api(f"/actions/runs/{rid}/jobs")["jobs"]
        checked = set()
        for j in jobs:
            try:
                log = api(f"/actions/jobs/{j['id']}/logs", raw=True).decode("utf-8", "replace")
            except Exception as ex:  # noqa: BLE001
                log = ""
                q("INFO", "PV-L", f"run {rid} job {j['id']} log unavailable: {ex}")
            m = re.findall(r"HEAD is now at ([0-9a-f]{7,40})", log)
            if m:
                checked.add(m[0])
            elif re.search(r"git checkout --progress --force -B \S+ refs/remotes/origin/", log):
                checked.add("branch-tip:" + r["head_sha"][:7])
        cls = "unknown"
        merge_of = ""
        full = []
        for c in checked:
            c2 = c.split(":")[-1]
            sha = git("rev-parse", c2) or c2
            full.append(sha)
        if full and all(s.startswith(EXEC_SHA[:7]) or s == EXEC_SHA for s in full):
            cls = "commit-exact"
        elif full:
            parents = git("log", "-1", "--format=%P", full[0]).split()
            if EXEC_SHA in parents:
                cls = "merge-tree"
                merge_of = f"merge {full[0][:10]} = {EXEC_SHA[:10]} into {[p[:10] for p in parents if p != EXEC_SHA]}"
        ok = r["head_sha"] == EXEC_SHA and r["conclusion"] == "success" and r["status"] == "completed"
        row = {"run": rid, "label": label, "workflow": r["name"], "event": r["event"], "head_sha": r["head_sha"],
               "attempt": r["run_attempt"], "conclusion": r["conclusion"], "jobs": [(j["name"], j["conclusion"]) for j in jobs],
               "checked_out": sorted(full), "class": cls, "merge": merge_of}
        table.append(row)
        q("PASS" if ok else "FAIL", f"PV-R{rid}", f"{label}: {r['event']} head {r['head_sha'][:10]} attempt {r['run_attempt']} {r['conclusion']}; "
          f"checked out {', '.join(s[:10] for s in sorted(full)) or '?'} -> {cls.upper()} {merge_of}")
    json.dump(table, open(os.path.join(a.out, "runs.json"), "w"), indent=1)

    for aid, (rid, name, want) in ARTIFACTS.items():
        art = api(f"/actions/artifacts/{aid}")
        dig = (art.get("digest") or "").replace("sha256:", "")
        ok = art["name"] == name and art["workflow_run"]["id"] == rid and dig == want and not art["expired"]
        q("PASS" if ok else "FAIL", f"PV-A{aid}", f"{art['name']} run {art['workflow_run']['id']} digest {dig[:16]}... expired={art['expired']} "
          f"(M1_EVIDENCE {want[:16]}...)")

    blob = api(f"/actions/artifacts/{REVIEWED}/zip", raw=True)
    zsha = hashlib.sha256(blob).hexdigest()
    q("PASS" if zsha == ARTIFACTS[REVIEWED][2] else "FAIL", "PV-10", f"reviewed artifact {REVIEWED} downloaded: zip sha256 {zsha}")
    outer = zipfile.ZipFile(io.BytesIO(blob))
    sums = outer.read("evidence/SHA256SUMS.txt").decode()
    inner_name = [n for n in outer.namelist() if n.startswith("dist/") and n.endswith(".zip")][0]
    inner = outer.read(inner_name)
    ih = hashlib.sha256(inner).hexdigest()
    q("PASS" if ih in sums else "FAIL", "PV-11", f"inner review zip {os.path.basename(inner_name)} sha256 {ih} (listed in the author's SHA256SUMS)")
    iz = zipfile.ZipFile(io.BytesIO(inner))
    for n in iz.namelist():
        if n.endswith(".exe"):
            b = iz.read(n)
            h = hashlib.sha256(b).hexdigest()
            q("PASS" if h in sums and EXEC_SHA.encode() in b else "FAIL", "PV-12",
              f"{n.split('/')[-1]} sha256 {h}; listed in SHA256SUMS={h in sums}; embeds source {EXEC_SHA[:10]}={EXEC_SHA.encode() in b}")
        if n.endswith("README-REVIEW.txt"):
            t = iz.read(n).decode("utf-8", "replace")
            stale = "not connected" in t and "binding pending" in t
            q("FINDING" if stale else "PASS", "PV-13", "README-REVIEW still describes blueberry.exe as 'Agent service not connected (desktop binding pending)'"
              if stale else "README-REVIEW consistent with the M1 transport binding")
    open(os.path.join(a.out, "SHA256SUMS.author.txt"), "w").write(sums)
    json.dump(RES, open(os.path.join(a.out, "provenance.json"), "w"), indent=1)
    print("QA-SUMMARY provenance pass=%d fail=%d finding=%d" % tuple(sum(1 for k, _, _ in RES if k == x) for x in ("PASS", "FAIL", "FINDING")))
    return 1 if any(k == "FAIL" for k, _, _ in RES) else 0


if __name__ == "__main__":
    sys.exit(main())
