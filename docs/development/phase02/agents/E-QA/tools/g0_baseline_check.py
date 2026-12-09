#!/usr/bin/env python3
"""E-QA independent baseline check (Phase 02, E0). Read-only; run from a clone of hassan-anari/Blueberry
with all refs fetched (git fetch origin '+refs/heads/*:refs/remotes/origin/*' '+refs/pull/*/head:refs/remotes/pr/*').
Usage: python3 g0_baseline_check.py [--repo PATH] [--ref REF] [--cc gcc]
Exit 0 only if every check PASSes. Prints one line per check: PASS|FAIL|NOT RUN <id> <detail>.
This script is QA-owned evidence tooling, not production code."""
import argparse, hashlib, json, os, subprocess, sys, tempfile

MAIN = "dc5f72968cca36cfa4dddab76f097c0c2eb1bc1e"
PINS = {"2": "b35a95e86509e695b91a89ab17c50f5cc1a654d7", "3": "520adf1ca572467162771cf1572ddae4f2112378",
        "4": "0aa0039e59cdadd04ce89f8f8b50afe2a0cb2f7a", "6": "1f7250bf15921bf3b2b47cf7149470a1edf63173",
        "7": "03a02128c19406b810ed12cb3151c128bfa93f53", "8": "62cd866b592a4f49ebb7b83bdc9583dce03d8d0a",
        "9": "e078bf748b17ebceca0beee26d27562adede5b88"}
PR9_TESTED = "4901a42b67a12a98b3a374ea7790b4f0f55b6b84"
FROZEN_SHA256 = {  # at main dc5f729
    "docs/freeze/FEATURE_INVENTORY.json": "8cbdaee97768b3cc8ea6759fad29d05ad00ad422e5f35b0547ce5127af74991d",
    "docs/design/SCREEN_INVENTORY.json": "4faa87cc02922d547ac979c7d88bb07519a0c0cc9ed59222b392308c4c96bd4f",
    "docs/design/navigation/NAVIGATION_ROUTING.json": "6bef07bdac0fc0e0afb3d4e7947a7247de3ba6a267507581b2d5082b13ca0e7c",
    # owner-approved revision 0.3.1-dec021-icons (PH02-DEC-021, G3_FINAL_ACCEPTANCE.md §9): revision + icons object only
    "docs/design/DESIGN_TOKENS.json": "dbae4252e51533a3e741c6028263e57a30f6c100d4a5f6008ec9b15c0c37a828",
    "docs/design/APPROVAL_REGISTER.json": "2cdfe995f43dfbe0f3a27a40214bd392c05c0d4345745c0827ea6a8d12d46167",
}
# historical frozen hashes at main dc5f729 for files revised later by owner decision; exact match still required there
BASELINE_SHA256_AT_MAIN = {
    "docs/design/DESIGN_TOKENS.json": "5a27cfbb73d438e43fe448e4efabff5467b839947dac6810e32d19c337030656",  # 0.3.0-final-design-closure
}
CUI_PATCH_SHA256 = {  # PR #4 @ 0aa0039, spikes/native_media/patches/cui/
    "0001-textarea-rtl-shaping.patch": "7a15afbedd93d46eaf3e626c96c26e25ffbb36c6650c047bd11c3c11e395d06e",
    "0002-image-update-no-redraw-in-frame.patch": "53a8d5891410a51ea45e93be0efe58f2beaf82daa09186251601cf2183a97477",
}
results = []
def rec(status, cid, detail): results.append((status, cid, detail)); print(f"{status:8} {cid:28} {detail}")
def git(repo, *a, binary=False):
    r = subprocess.run(["git", "-C", repo, *a], capture_output=True)
    if r.returncode: raise RuntimeError(r.stderr.decode(errors="replace").strip())
    return r.stdout if binary else r.stdout.decode().strip()

def main():
    ap = argparse.ArgumentParser(); ap.add_argument("--repo", default="."); ap.add_argument("--ref", default=MAIN)
    ap.add_argument("--cc", default="gcc"); a = ap.parse_args(); R, ref = a.repo, a.ref
    rec("PASS" if git(R, "rev-parse", "origin/main") == MAIN else "FAIL", "B01.main-frozen", git(R, "rev-parse", "origin/main"))
    for n, sha in PINS.items():
        try: ok = git(R, "cat-file", "-t", sha) == "commit"
        except RuntimeError: ok = False
        rec("PASS" if ok else "FAIL", f"B02.pin-pr{n}", sha)
    try:
        lr = dict(l.split("\t")[::-1] for l in git(R, "ls-remote", "origin").splitlines())
        for n, sha in PINS.items():
            rec("PASS" if lr.get(f"refs/pull/{n}/head") == sha else "FAIL", f"B03.remote-pr{n}-unchanged", lr.get(f"refs/pull/{n}/head"))
    except Exception as e: rec("NOT RUN", "B03.remote-pins", str(e))
    try:
        anc = subprocess.run(["git", "-C", R, "merge-base", "--is-ancestor", PR9_TESTED, PINS["9"]]).returncode == 0
        src = git(R, "diff", "--name-only", PR9_TESTED, PINS["9"], "--", "spikes", ".github")
        rec("PASS" if anc and not src else "FAIL", "B04.pr9-tested-vs-head", f"ancestor={anc} source-diff={'none' if not src else src}")
    except RuntimeError as e: rec("FAIL", "B04.pr9-tested-vs-head", str(e))
    at_main = git(R, "rev-parse", f"{ref}^{{commit}}") == MAIN
    for p, h in FROZEN_SHA256.items():
        if at_main: h = BASELINE_SHA256_AT_MAIN.get(p, h)
        got = hashlib.sha256(git(R, "show", f"{ref}:{p}", binary=True)).hexdigest()
        rec("PASS" if got == h else "FAIL", "B05.frozen-hash", f"{p} {got[:16]}")
    fi = json.loads(git(R, "show", f"{ref}:docs/freeze/FEATURE_INVENTORY.json"))
    feats = fi["features"]; ids = [f["id"] for f in feats]
    from collections import Counter
    v = Counter(f["version"] for f in feats)
    rec("PASS" if len(feats) == 267 and len(set(ids)) == 267 and v == Counter({"V1": 251, "V2": 9, "Future": 7}) else "FAIL",
        "B06.inventory-267", f"n={len(feats)} unique={len(set(ids))} {dict(v)}")
    nr = json.loads(git(R, "show", f"{ref}:docs/design/navigation/NAVIGATION_ROUTING.json"))
    rec("PASS" if (len(nr["screens"]), len(nr["overlays"]), len(nr["external"])) == (46, 11, 4) else "FAIL",
        "B07.routes-46-11-4", f"{len(nr['screens'])}/{len(nr['overlays'])}/{len(nr['external'])}")
    ar = json.loads(git(R, "show", f"{ref}:docs/design/APPROVAL_REGISTER.json"))
    rec("PASS" if ar["counts"].get("base_design_references") == 63 and len(ar["surfaces"]) == 63 else "FAIL",
        "B08.design-refs-63", f"counts={ar['counts'].get('base_design_references')} surfaces={len(ar['surfaces'])}")
    pngs = [p for p in git(R, "ls-tree", "-r", "--name-only", ref, "docs/design/layouts").splitlines()
            if p.endswith(".png") and "/history/" not in p and "/drafts/" not in p]
    rec("PASS" if len(pngs) == 110 else "FAIL", "B09.canonical-png-110", str(len(pngs)))
    for name, h in CUI_PATCH_SHA256.items():
        got = hashlib.sha256(git(R, "show", f"{PINS['4']}:spikes/native_media/patches/cui/{name}", binary=True)).hexdigest()
        rec("PASS" if got == h else "FAIL", "B10.cui-patch-hash", f"{name} {got[:16]}")
    # cheap compile seam: every PR #9 public header compiles standalone as strict C99 (host compiler, NOT Windows)
    with tempfile.TemporaryDirectory() as td:
        subprocess.run(f"git -C '{R}' archive {PINS['9']} spikes/unified_foundation/include | tar -x -C '{td}'", shell=True, check=True)
        inc = os.path.join(td, "spikes/unified_foundation/include/bbf")
        for h in sorted(os.listdir(inc)):
            src = os.path.join(td, "t.c"); open(src, "w").write(f'#include "{h}"\nint main(void){{return 0;}}\n')
            try:
                r = subprocess.run([a.cc, "-std=c99", "-Wall", "-Wextra", "-pedantic", "-Werror", "-I", inc, "-c", src, "-o", os.devnull], capture_output=True)
                rec("PASS" if r.returncode == 0 else "FAIL", "B11.pr9-header-c99", f"{h} (host {a.cc}, not MinGW/Windows)")
            except FileNotFoundError: rec("NOT RUN", "B11.pr9-header-c99", f"{a.cc} unavailable")
    fails = [r for r in results if r[0] != "PASS"]
    print(f"SUMMARY total={len(results)} pass={len(results)-len(fails)} other={len(fails)}")
    return 1 if fails else 0
if __name__ == "__main__": sys.exit(main())
