#!/usr/bin/env python3
"""PH06-MA-I02 MA-06 CI helper: a THROW-AWAY combined tree of PR #101 (Media) and PR #93 (Subtitle Studio) for the real
handoff test. Runs `git merge --no-commit` of the Studio head into the checked-out Media head and resolves only the
known, independent overlaps (both PRs add separate #ifdef-guarded blocks at the same place; both add i18n keys):
  * C/C header blocks: ours (#ifdef BB_ENG_MEDIA_WORKFLOW ...) + "#endif" + theirs (#ifdef BB_ENG_SUBTITLE_STUDIO ...)
  * assets/i18n/*.json: union of keys (a key both sides define with different text -> failure)
Any other conflict fails the job (a real coordination item). Nothing is committed or pushed.
CONT-B: then applies the MA-06 dependent patch of PR #93 (tools/ci/ma06/pr93_ma06_import.patch: import into the existing
content item, reuse of an identical stored transcript document, explicit oversize refusal before anything is created, no
truncating open). It exists ONLY in this throw-away tree; it is never pushed to PR #93. --check-only REF verifies that
the patch still applies to another Studio head (reported, nothing changed)."""
import json, re, subprocess, sys

class R:
    def __init__(self, p): self.returncode, self.stdout, self.stderr = p.returncode, p.stdout.decode("utf-8", "replace"), p.stderr.decode("utf-8", "replace")
def sh(*a, check=True):   # bytes then UTF-8 (the Windows runner's Python would otherwise decode with the ANSI code page)
    p = subprocess.run(a, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    if check and p.returncode: raise SystemExit("%s failed: %s" % (" ".join(a), p.stderr.decode("utf-8", "replace")))
    return R(p)

PATCH = "tools/ci/ma06/pr93_ma06_import.patch"
if sys.argv[1] == "--check-only":   # does the patch apply to this Studio head's files? (no merge, nothing changed)
    import os, tempfile
    ref = sys.argv[2]
    with tempfile.TemporaryDirectory() as d:
        for f in ("src/ui/bb_subtitle.c", "src/ui/bb_subtitle.h"):
            os.makedirs(os.path.join(d, os.path.dirname(f)), exist_ok=True)
            open(os.path.join(d, f), "wb").write(subprocess.run(["git", "show", "%s:%s" % (ref, f)], stdout=subprocess.PIPE, check=True).stdout)
        r = subprocess.run(["git", "apply", "--check", os.path.abspath(PATCH)], cwd=d, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        print("patch applies to %s: %s %s" % (ref, "yes" if r.returncode == 0 else "NO", r.stderr.decode("utf-8", "replace")[-500:]))
        sys.exit(r.returncode)
ref = sys.argv[1]
r = sh("git", "-c", "user.name=ci", "-c", "user.email=ci@invalid", "merge", "--no-commit", "--no-ff", ref, check=False)
print(r.stdout[-2000:], r.stderr[-1000:])
files = sh("git", "diff", "--name-only", "--diff-filter=U").stdout.split()
bad = []
for f in files:
    if f.startswith("assets/i18n/") and f.endswith(".json"):
        ours = json.loads(sh("git", "show", ":2:" + f).stdout)
        theirs = json.loads(sh("git", "show", ":3:" + f).stdout)
        merged = dict(ours)
        for k, v in theirs.items():
            if k in merged and merged[k] != v:
                bad.append("%s: key %s differs" % (f, k))
            merged[k] = merged.get(k, v)
        lines = ["{"] + [" %s: %s," % (json.dumps(k, ensure_ascii=False), json.dumps(v, ensure_ascii=False)) for k, v in merged.items()]
        lines[-1] = lines[-1].rstrip(",")
        open(f, "w", encoding="utf-8").write("\n".join(lines + ["}"]) + "\n")
        print("resolved %s: %d + %d keys -> %d" % (f, len(ours), len(theirs), len(merged)))
        continue
    s = open(f, encoding="utf-8").read()
    def fix(m):
        a, b = m.group(1), m.group(2)
        if a.lstrip().startswith("#ifdef BB_ENG_MEDIA_WORKFLOW") and b.lstrip().startswith("#ifdef BB_ENG_SUBTITLE_STUDIO"):
            return a + "#endif\n" + b
        bad.append("%s: unexpected conflict block" % f)
        return m.group(0)
    s2 = re.sub(r"<<<<<<< [^\n]*\n(.*?)=======\n(.*?)>>>>>>> [^\n]*\n", fix, s, flags=re.S)
    open(f, "w", encoding="utf-8").write(s2)
    print("resolved %s" % f)
if bad:
    print("\n".join(bad)); sys.exit(1)
import hashlib
print("MA-06 dependent patch %s sha256 %s" % (PATCH, hashlib.sha256(open(PATCH, "rb").read()).hexdigest()))
r = sh("git", "apply", "--whitespace=nowarn", PATCH, check=False)
if r.returncode:
    print("MA-06 dependent patch does not apply to the combined tree:", r.stderr); sys.exit(1)
print("MA-06 dependent patch applied (throw-away tree only)")
print("combined tree ready (not committed)")
